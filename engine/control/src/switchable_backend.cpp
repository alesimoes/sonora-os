// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/switchable_backend.h"

#include <utility>

#include "sonora/output_names.h"
#include "sonora/playback_device.h"

namespace sonora {

namespace {

api::AudioDeviceInfo* find_device(std::vector<api::AudioDeviceInfo>& devices, const std::string& id) {
    for (api::AudioDeviceInfo& d : devices) {
        if (d.id == id) return &d;
    }
    return nullptr;
}

std::string quoted(const std::string& device) {
    return device.empty() ? std::string("the default device") : "\"" + device + "\"";
}

}  // namespace

std::vector<api::AudioDeviceInfo> group_devices(const std::vector<backend::PortInfo>& capture,
                                                const std::vector<backend::PortInfo>& playback) {
    std::vector<api::AudioDeviceInfo> devices;
    for (const auto* side : {&capture, &playback}) {
        for (const backend::PortInfo& p : *side) {
            api::AudioDeviceInfo* d = find_device(devices, p.device);
            if (d == nullptr) {
                devices.push_back(api::AudioDeviceInfo{p.device, 0, 0, false});
                d = &devices.back();
            }
            ++(side == &capture ? d->capture_channels : d->playback_channels);
            d->usb = d->usb || p.usb;
        }
    }
    return devices;
}

SwitchableBackend::SwitchableBackend(Factory make) : make_(std::move(make)) {}

SwitchableBackend::~SwitchableBackend() {
    deactivate();
    for (auto& b : retired_) b->deactivate();
}

void SwitchableBackend::ports(std::vector<backend::PortInfo>& capture,
                              std::vector<backend::PortInfo>& playback) {
    backend::AudioBackend* b = owned_.get();
    // With none open, a backend of its own asks the server, and is gone
    // before this returns.
    std::unique_ptr<backend::AudioBackend> probe;
    if (b == nullptr) {
        probe = make_();
        b = probe.get();
    }
    if (b == nullptr) {
        capture.clear();
        playback.clear();
        return;
    }
    capture = b->physical_capture_ports();
    playback = b->physical_playback_ports();
}

std::vector<backend::PortInfo> SwitchableBackend::physical_capture_ports() {
    if (owned_) return owned_->physical_capture_ports();
    const std::unique_ptr<backend::AudioBackend> probe = make_();
    return probe ? probe->physical_capture_ports() : std::vector<backend::PortInfo>();
}

std::vector<backend::PortInfo> SwitchableBackend::physical_playback_ports() {
    if (owned_) return owned_->physical_playback_ports();
    const std::unique_ptr<backend::AudioBackend> probe = make_();
    return probe ? probe->physical_playback_ports() : std::vector<backend::PortInfo>();
}

bool SwitchableBackend::open(const backend::BackendConfig& config,
                             backend::ProcessCallback& callback, std::string& error) {
    config_ = config;
    callback_ = &callback;
    std::unique_ptr<backend::AudioBackend> b = make_();
    if (!b) {
        error = "this engine was built with no such audio backend";
        reason_ = error;
        return false;
    }
    if (!b->open(config_, *callback_, error)) {
        reason_ = error;
        return false;
    }
    install(std::move(b));
    return true;
}

bool SwitchableBackend::activate(std::string& error) {
    if (!owned_) {
        error = reason_.empty() ? std::string("no audio device is open") : reason_;
        return false;
    }
    if (!owned_->activate(error)) {
        retire();
        reason_ = error;
        return false;
    }
    reason_.clear();
    return true;
}

bool SwitchableBackend::open_on(const std::string& device, std::string& error) {
    std::unique_ptr<backend::AudioBackend> b = make_();
    if (!b) {
        error = "this engine was built with no such audio backend";
        return false;
    }
    backend::BackendConfig c = config_;
    c.capture_device = device;
    // A backend that fails here is destroyed at once: it never ran, so no
    // reader can hold it.
    if (!b->open(c, *callback_, error) || !b->activate(error)) return false;
    b->connect_inputs_in_order();
    // A device change and a restart in place open here: without this the
    // engine plays into ports nothing listens to.
    b->connect_outputs_in_order();
    install(std::move(b));
    reason_.clear();
    return true;
}

void SwitchableBackend::install(std::unique_ptr<backend::AudioBackend> b) {
    owned_ = std::move(b);
    current_.store(owned_.get(), std::memory_order_release);
}

void SwitchableBackend::retire() {
    if (!owned_) return;
    current_.store(nullptr, std::memory_order_release);
    owned_->release();
    retired_.push_back(std::move(owned_));
}

bool SwitchableBackend::switch_to(const std::string& device, std::string& why) {
    why.clear();
    if (callback_ == nullptr) {
        why = "the engine has not opened its audio yet";
        refused_ = why;
        return false;
    }
    std::vector<backend::PortInfo> capture, playback;
    ports(capture, playback);
    std::vector<api::AudioDeviceInfo> devices = group_devices(capture, playback);
    if (!device.empty()) {
        const api::AudioDeviceInfo* d = find_device(devices, device);
        if (d == nullptr) {
            why = quoted(device) + " is not connected; refresh the list";
        } else if (d->capture_channels == 0) {
            why = quoted(device) + " has no inputs to record from";
        }
        if (!why.empty()) {
            refused_ = why;
            return false;
        }
    }
    backend::AudioBackend* const was = owned_.get();
    const std::string old_device = was != nullptr ? was->capture_device() : std::string();
    if (was != nullptr && !was->fatal() && !device.empty() && old_device == device) {
        refused_.clear();
        return true;
    }
    // The old stream stops before the new one starts: one callback at a time.
    retire();
    std::string error;
    if (open_on(device, error)) {
        refused_.clear();
        return true;
    }
    why = quoted(device) + " would not open: " + error;
    std::string again;
    if (was != nullptr && open_on(old_device, again)) {
        why += "; " + quoted(old_device) + " is in use again";
    } else {
        reason_ = why;
        if (was != nullptr) why += "; the device in use before would not open again either";
    }
    refused_ = why;
    return false;
}

bool SwitchableBackend::try_open(const std::string& device, std::string& why) {
    why.clear();
    if (owned_) return true;
    if (callback_ == nullptr) {
        why = "the engine has not opened its audio yet";
        return false;
    }
    if (!device.empty()) {
        std::vector<backend::PortInfo> capture, playback;
        ports(capture, playback);
        std::vector<api::AudioDeviceInfo> devices = group_devices(capture, playback);
        const api::AudioDeviceInfo* d = find_device(devices, device);
        if (d == nullptr || d->capture_channels == 0) {
            why = quoted(device) + " is not connected";
            reason_ = why;
            return false;
        }
    }
    std::string error;
    if (open_on(device, error)) return true;
    why = quoted(device) + " would not open: " + error;
    reason_ = why;
    return false;
}

bool SwitchableBackend::let_go() {
    if (!owned_ || !owned_->fatal()) return false;
    reason_ = owned_->fatal_reason();
    retire();
    return true;
}

api::AudioOutputReport SwitchableBackend::output_report() const {
    api::AudioOutputReport r;
    r.chosen = config_.playback_device;
    r.current = playback_device();
    r.refused = output_refused_;
    // A renumbered choice is reported as it is called now: the interface
    // compares the two names. The ports are listed only when the ids differ.
    if (!r.current.empty() && r.current != r.chosen &&
        backend::without_server_id(r.current) == backend::without_server_id(r.chosen) &&
        backend::present_name(owned_->physical_playback_ports(), r.chosen) == r.current) {
        r.chosen = r.current;
    }
    return r;
}

bool SwitchableBackend::choose_output(const std::string& device, std::string& why) {
    why.clear();
    // Not a device: which one it is changes with the desktop's settings.
    const bool follow = device == api::kAudioOutputSystem;
    if (!device.empty() && !follow) {
        std::vector<backend::PortInfo> capture, playback;
        ports(capture, playback);
        std::vector<api::AudioDeviceInfo> devices = group_devices(capture, playback);
        const api::AudioDeviceInfo* d = find_device(devices, device);
        if (d == nullptr) {
            why = quoted(device) + " is not connected; refresh the list";
        } else if (d->playback_channels == 0) {
            why = quoted(device) + " has no outputs to play through";
        }
    }
    const bool live = owned_ && !owned_->fatal();
    // -1: a backend that writes to the card it records from.
    if (why.empty() && live && !device.empty() && owned_->connected_output_count() < 0) {
        why = "this audio system plays through the device it records from";
    }
    if (why.empty()) {
        const std::string before = config_.playback_device;
        config_.playback_device = device;
        // With no stream the choice waits for the next open.
        if (live && owned_->connected_output_count() >= 0 &&
            !owned_->choose_playback_device(device)) {
            why = quoted(device) + " would not take the outputs";
            config_.playback_device = before;
            owned_->choose_playback_device(before);
        }
    }
    output_refused_ = why;
    return why.empty();
}

bool SwitchableBackend::return_to_output() {
    if (!owned_ || owned_->fatal()) return false;
    const std::string on = owned_->playback_device();
    if (on.empty()) return false;
    const std::string wanted = config_.playback_device;
    const std::vector<backend::PortInfo> all = owned_->physical_playback_ports();
    const std::vector<backend::PortInfo> pick =
        backend::select_playback(all, wanted, owned_->capture_device());
    if (pick.empty() || pick.front().device == on) return false;
    // With no choice and no default named by the server, the pick is a guess
    // between devices: no reason to move what already plays.
    if (pick.front().device != backend::present_name(all, wanted) &&
        !backend::has_system_default(all)) {
        return false;
    }
    return owned_->choose_playback_device(wanted);
}

api::AudioDeviceReport SwitchableBackend::report() {
    api::AudioDeviceReport r;
    std::vector<backend::PortInfo> capture, playback;
    ports(capture, playback);
    r.devices = group_devices(capture, playback);
    r.sample_rate = config_.required_rate;
    r.refused = refused_;
    backend::AudioBackend* const b = owned_.get();
    const std::string device = b != nullptr ? b->capture_device() : std::string();
    if (b != nullptr && !device.empty() && !b->fatal()) {
        r.state = api::AudioDeviceState::Running;
        r.current = device;
        r.buffer_frames = b->buffer_frames();
        // ADR-0273: the chooser follows a device change.
        const std::string plays_on = b->playback_device();
        r.output_names =
            output_names_of(playback, plays_on.empty() ? device : plays_on, config_.outputs);
        return r;
    }
    r.state = api::AudioDeviceState::None;
    if (b != nullptr && b->fatal()) {
        r.reason = b->fatal_reason();
    } else if (!reason_.empty()) {
        r.reason = reason_;
    } else if (b == nullptr) {
        r.reason = "no audio stream is open";
    } else {
        r.reason = r.devices.empty() ? "no audio device is connected"
                                     : "no audio device is chosen; pick one to record from";
    }
    return r;
}

// --- forwarded ---

int SwitchableBackend::connect_inputs_in_order() {
    return owned_ ? owned_->connect_inputs_in_order() : 0;
}

int SwitchableBackend::connect_outputs_in_order() {
    return owned_ ? owned_->connect_outputs_in_order() : 0;
}

int SwitchableBackend::connected_output_count() const {
    const backend::AudioBackend* b = current();
    return b != nullptr ? b->connected_output_count() : 0;
}

bool SwitchableBackend::choose_playback_device(const std::string& device) {
    config_.playback_device = device;
    return owned_ && owned_->choose_playback_device(device);
}

std::string SwitchableBackend::playback_device() const {
    const backend::AudioBackend* b = current();
    return b != nullptr ? b->playback_device() : std::string();
}

int SwitchableBackend::connected_input_count() const {
    const backend::AudioBackend* b = current();
    return b != nullptr ? b->connected_input_count() : 0;
}

bool SwitchableBackend::input_connected(uint32_t index) const {
    const backend::AudioBackend* b = current();
    return b != nullptr && b->input_connected(index);
}

bool SwitchableBackend::choose_capture_device(const std::string& device) {
    return owned_ && owned_->choose_capture_device(device);
}

void SwitchableBackend::deactivate() noexcept {
    if (owned_) owned_->deactivate();
}

uint32_t SwitchableBackend::sample_rate() const {
    const backend::AudioBackend* b = current();
    return b != nullptr ? b->sample_rate() : config_.required_rate;
}

uint32_t SwitchableBackend::buffer_frames() const {
    const backend::AudioBackend* b = current();
    return b != nullptr ? b->buffer_frames() : 0;
}

uint32_t SwitchableBackend::xruns() const {
    const backend::AudioBackend* b = current();
    return b != nullptr ? b->xruns() : 0;
}

uint32_t SwitchableBackend::clock_discontinuities() const {
    const backend::AudioBackend* b = current();
    return b != nullptr ? b->clock_discontinuities() : 0;
}

bool SwitchableBackend::fatal() const {
    const backend::AudioBackend* b = current();
    return b != nullptr && b->fatal();
}

std::string SwitchableBackend::fatal_reason() const {
    const backend::AudioBackend* b = current();
    return b != nullptr ? b->fatal_reason() : std::string();
}

std::string SwitchableBackend::capture_device() const {
    const backend::AudioBackend* b = current();
    return b != nullptr ? b->capture_device() : std::string();
}

uint32_t SwitchableBackend::reported_latency() const {
    const backend::AudioBackend* b = current();
    return b != nullptr ? b->reported_latency() : 0;
}

}  // namespace sonora
