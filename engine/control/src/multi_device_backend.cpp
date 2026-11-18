// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/multi_device_backend.h"

#include "sonora/device_binding.h"
#include "sonora/device_set_host.h"

namespace sonora {

MultiDeviceBackend::MultiDeviceBackend(DeviceSetHost& host, uint32_t max_period,
                                       const clock_domain::ServoConfig& servo)
    : host_(host), max_period_(max_period), servo_(servo) {}

MultiDeviceBackend::~MultiDeviceBackend() { deactivate(); }

std::vector<backend::PortInfo> device_set_ports(const InterfaceMap& map, bool capture) {
    std::vector<backend::PortInfo> out;
    for (const InterfaceSlot& s : map.interfaces()) {
        const uint32_t first = capture ? s.first_input : s.first_output;
        const uint32_t count = capture ? s.inputs : s.outputs;
        for (uint32_t c = 0; c < count; ++c) {
            const uint32_t global = first + c;
            out.push_back({kMultiDeviceName,
                           std::string(kMultiDeviceName) + (capture ? ":capture_" : ":playback_") +
                               std::to_string(global + 1),
                           global, true});
        }
    }
    return out;
}

std::vector<backend::PortInfo> MultiDeviceBackend::physical_capture_ports() {
    return device_set_ports(host_.is_open() ? host_.map() : InterfaceMap(host_.devices().enumerate()), true);
}

std::vector<backend::PortInfo> MultiDeviceBackend::physical_playback_ports() {
    return device_set_ports(host_.is_open() ? host_.map() : InterfaceMap(host_.devices().enumerate()), false);
}

bool MultiDeviceBackend::open(const backend::BackendConfig& config, backend::ProcessCallback& callback,
                              std::string& error) {
    if (opened_) {
        error = "the audio backend is already open";
        return false;
    }
    const std::vector<backend::DeviceInfo> present = host_.devices().enumerate();
    if (present.empty()) {
        error = "no audio interface is present";
        return false;
    }
    host_.set_downstream(&callback);
    if (!host_.open(InterfaceMap(present), config.required_rate, max_period_, servo_, error)) return false;
    opened_ = true;
    return true;
}

// DeviceSetHost::open() has activated the set already: every interface's
// clock has to be running before the domain can start locking.
bool MultiDeviceBackend::activate(std::string& error) {
    if (!opened_ || !host_.is_open()) {
        error = "the audio interfaces are not open";
        return false;
    }
    return true;
}

int MultiDeviceBackend::connect_inputs_in_order() { return connected_input_count(); }

int MultiDeviceBackend::connected_input_count() const {
    if (!host_.is_open()) return 0;
    const auto& slots = host_.map().interfaces();
    uint32_t n = 0;
    for (uint32_t s = 0; s < slots.size(); ++s) {
        if (host_.devices().state(host_.device_of(s)) != backend::DeviceState::Gone) n += slots[s].inputs;
    }
    return static_cast<int>(n);
}

bool MultiDeviceBackend::input_connected(uint32_t index) const {
    if (!host_.is_open()) return false;
    const auto& slots = host_.map().interfaces();
    for (uint32_t s = 0; s < slots.size(); ++s) {
        if (index < slots[s].first_input || index >= slots[s].first_input + slots[s].inputs) continue;
        return host_.devices().state(host_.device_of(s)) != backend::DeviceState::Gone;
    }
    return false;
}

// Every interface present is open; there is no one device to choose.
bool MultiDeviceBackend::choose_capture_device(const std::string&) { return false; }

void MultiDeviceBackend::deactivate() noexcept {
    if (!opened_) return;
    host_.close();
    opened_ = false;
}

uint32_t MultiDeviceBackend::sample_rate() const { return host_.devices().sample_rate(); }

uint32_t MultiDeviceBackend::buffer_frames() const {
    return host_.is_open() ? host_.devices().buffer_frames() : 0;
}

uint32_t MultiDeviceBackend::xruns() const {
    if (!host_.is_open()) return 0;
    uint32_t n = 0;
    for (uint32_t d = 0; d < host_.devices().device_count(); ++d) n += host_.devices().xruns(d);
    return n;
}

// The followers' jumps are the clock domain's markers, per take; the master's
// clock, which the session runs on, does not step.
uint32_t MultiDeviceBackend::clock_discontinuities() const { return 0; }

bool MultiDeviceBackend::fatal() const { return host_.is_open() && host_.devices().fatal(); }

std::string MultiDeviceBackend::fatal_reason() const { return host_.devices().fatal_reason(); }

std::string MultiDeviceBackend::capture_device() const { return opened_ ? kMultiDeviceName : ""; }

uint32_t MultiDeviceBackend::reported_latency() const {
    if (!host_.is_open()) return 0;
    const InterfaceSlot& m = host_.map().interfaces()[host_.map().master()];
    return m.reported_in_latency + m.reported_out_latency;
}

}  // namespace sonora
