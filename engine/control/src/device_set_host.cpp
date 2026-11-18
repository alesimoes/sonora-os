// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/device_set_host.h"

#include <algorithm>
#include <cstdio>
#include <utility>

#include "sonora/playback_controller.h"
#include "sonora/session.h"

namespace sonora {

DeviceSetHost::DeviceSetHost(backend::DeviceSet& set, Session& session)
    : set_(set), session_(session) {
    for (auto& l : lost_at_) l.store(kNotLost, std::memory_order_relaxed);
}

DeviceSetHost::~DeviceSetHost() { close(); }

bool DeviceSetHost::open(const InterfaceMap& map, uint32_t rate, uint32_t max_period,
                         const clock_domain::ServoConfig& servo, std::string& error) {
    close();
    const auto& slots = map.interfaces();
    if (slots.empty() || slots.size() > kMaxAlignedDevices) {
        error = "between 1 and " + std::to_string(kMaxAlignedDevices) +
                " interfaces open at once";
        return false;
    }
    map_ = map;
    rate_ = rate;
    max_period_ = max_period;
    servo_ = servo;
    backend::DeviceSetConfig config;
    config.client_name = "sonora";
    config.required_rate = rate;
    config.master.unit_key = slots[map.master()].unit_key;
    clock_domain::ClockDomainConfig dc;
    dc.max_period = max_period;
    dc.servo = servo;
    uint32_t next = 1;
    for (uint32_t s = 0; s < slots.size(); ++s) {
        if (s == map.master()) {
            device_[s] = 0;
            continue;
        }
        device_[s] = next++;
        config.followers.push_back({slots[s].unit_key});
        dc.follower_channels.push_back(slots[s].inputs);
        dc.follower_out_channels.push_back(slots[s].outputs);
    }
    domain_ = std::make_unique<clock_domain::ClockDomain>(set_, dc);
    // Every buffer the audio thread touches, before the first callback can run.
    inputs_.assign(map.total_inputs(), nullptr);
    scratch_.assign(static_cast<std::size_t>(map.total_outputs()) * max_period, 0.0f);
    outputs_.assign(map.total_outputs(), nullptr);
    for (std::size_t c = 0; c < outputs_.size(); ++c) outputs_[c] = scratch_.data() + c * max_period;
    for (auto& l : lost_at_) l.store(kNotLost, std::memory_order_relaxed);
    std::fill(std::begin(reported_), std::end(reported_), false);
    master_reported_ = false;
    last_frame_.store(0, std::memory_order_relaxed);

    if (!set_.open(config, *this, domain_->streams(), error)) {
        domain_.reset();
        return false;
    }
    if (!set_.activate(error)) {
        set_.deactivate();
        domain_.reset();
        return false;
    }
    open_ = true;
    return true;
}

void DeviceSetHost::close() noexcept {
    if (!open_) return;
    set_.deactivate();
    open_ = false;
    domain_.reset();
}

void DeviceSetHost::process(const backend::AudioBlock& block) noexcept {
    const uint32_t n = block.nframes;
    if (n > max_period_) {
        // ClockDomain::open_refusal() stops this at open; a backend that
        // changes its period later gets silence, counted, never an overflow.
        for (uint32_t c = 0; c < block.output_count; ++c) {
            if (block.outputs[c] != nullptr) std::fill(block.outputs[c], block.outputs[c] + n, 0.0f);
        }
        oversize_.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    domain_->process(block.frame_time, n);
    const auto& slots = map_.interfaces();
    for (uint32_t s = 0; s < slots.size(); ++s) {
        const InterfaceSlot& is = slots[s];
        const uint32_t dev = device_of(s);
        if (dev == 0) {
            for (uint32_t c = 0; c < is.inputs; ++c) {
                inputs_[is.first_input + c] = c < block.input_count ? block.inputs[c] : nullptr;
            }
            for (uint32_t c = 0; c < is.outputs && c < block.output_count; ++c) {
                outputs_[is.first_output + c] = block.outputs[c];
            }
            continue;
        }
        // The clock domain silenced this follower's inputs in the same
        // process() that saw it Gone, so this block is the first silent one.
        if (set_.state(dev) == backend::DeviceState::Gone &&
            lost_at_[s].load(std::memory_order_relaxed) == kNotLost) {
            lost_at_[s].store(block.frame_time, std::memory_order_release);
        }
        for (uint32_t c = 0; c < is.inputs; ++c) {
            inputs_[is.first_input + c] = domain_->input(dev - 1, c);
        }
    }
    const backend::AudioBlock flat{inputs_.data(),
                                   static_cast<uint32_t>(inputs_.size()),
                                   outputs_.data(),
                                   static_cast<uint32_t>(outputs_.size()),
                                   n,
                                   block.frame_time,
                                   block.callback_ns};
    if (downstream_ != nullptr) {
        downstream_->process(flat);
    } else {
        session_.process(flat);
    }
    for (uint32_t s = 0; s < slots.size(); ++s) {
        const uint32_t dev = device_of(s);
        if (dev == 0 || slots[s].outputs == 0) continue;
        domain_->push_output(dev - 1, outputs_.data() + slots[s].first_output, slots[s].outputs, n);
    }
    last_frame_.store(block.frame_time + n, std::memory_order_release);
}

bool DeviceSetHost::set_master(const std::string& master_key, std::string& error) {
    if (!open_) {
        error = "no interfaces are open";
        return false;
    }
    if (session_.transport().state() == TransportState::Recording) {
        error = "the clock master cannot change while a take records";
        return false;
    }
    if (map_.find(master_key) == nullptr) {
        error = "that interface is not open";
        return false;
    }
    std::vector<backend::DeviceInfo> present = set_.enumerate();
    const InterfaceMap previous = map_;
    const InterfaceMap next(present, master_key);
    if (next.empty() || next.interfaces()[next.master()].unit_key != master_key) {
        error = "that interface is not present";
        return false;
    }
    if (open(next, rate_, max_period_, servo_, error)) return true;
    std::string again;
    open(previous, rate_, max_period_, servo_, again);
    return false;
}

void DeviceSetHost::apply_clocks(const std::vector<DeviceClock>& by_interface) {
    if (!open_ || !domain_) return;
    const auto& slots = map_.interfaces();
    if (by_interface.size() != slots.size()) return;
    const DeviceClock& master = by_interface[map_.master()];
    for (uint32_t s = 0; s < slots.size(); ++s) {
        const uint32_t dev = device_of(s);
        if (dev == 0) continue;
        domain_->set_shared_clock(dev - 1, shares_clock(master, by_interface[s]));
    }
}

std::vector<DeviceLatency> DeviceSetHost::latencies(
    const std::vector<MeasuredLatency>& measured) const {
    std::vector<DeviceLatency> out;
    const auto& slots = map_.interfaces();
    for (uint32_t s = 0; s < slots.size(); ++s) {
        const InterfaceSlot& is = slots[s];
        DeviceLatency d;
        d.input_frames = is.reported_in_latency;
        d.output_frames = is.reported_out_latency;
        for (const MeasuredLatency& m : measured) {
            if (m.unit_key != is.unit_key) continue;
            d.input_frames = m.input_frames;
            d.output_frames = m.output_frames;
        }
        const uint32_t dev = device_of(s);
        d.domain_frames = dev == 0 || !domain_ ? 0 : domain_->follower(dev - 1).latency_frames();
        d.first_input = is.first_input;
        d.inputs = is.inputs;
        d.first_output = is.first_output;
        d.outputs = is.outputs;
        out.push_back(d);
    }
    return out;
}

bool DeviceSetHost::align(const std::vector<MeasuredLatency>& measured,
                          PlaybackController* playback, std::string& error) {
    std::vector<DeviceLatency> lat = latencies(measured);
    const DeviceAlignment a =
        align_devices(lat.data(), static_cast<uint32_t>(lat.size()), 0,
                      session_.config().playback.max_device_pad_frames);
    if (!session_.set_input_latency(a.record_latency, &error)) return false;
    if (playback != nullptr) playback->set_devices(std::move(lat));
    return true;
}

std::string DeviceSetHost::arm_refusal() const {
    if (!open_ || !domain_) return {};
    std::string why = domain_->open_refusal();
    if (!why.empty()) return "cannot record: " + why;
    const auto& slots = map_.interfaces();
    for (uint32_t s = 0; s < slots.size(); ++s) {
        const uint32_t dev = device_of(s);
        if (dev == 0) continue;
        const clock_domain::LockState l = domain_->follower(dev - 1).lock_state();
        if (l == clock_domain::LockState::Locked || l == clock_domain::LockState::Pinned) continue;
        const std::string which = interface_name(slots[s].number);
        if (l == clock_domain::LockState::Gone) return "cannot record: " + which + " is gone";
        return "cannot record: " + which + " is not locked to the clock master yet";
    }
    return {};
}

MayRecord DeviceSetHost::gate_record(MayRecord inner) const {
    return [this, inner = std::move(inner)](std::string& why) {
        why = arm_refusal();
        if (!why.empty()) return false;
        return !inner || inner(why);
    };
}

MayArm DeviceSetHost::gate_arm(MayArm inner) const {
    return [this, inner = std::move(inner)](std::size_t engine_track, std::string& why) {
        why = arm_refusal();
        if (!why.empty()) return false;
        return !inner || inner(engine_track, why);
    };
}

std::vector<DeviceLoss> DeviceSetHost::poll() {
    std::vector<DeviceLoss> out;
    if (!open_) return out;
    const auto& slots = map_.interfaces();
    for (uint32_t s = 0; s < slots.size(); ++s) {
        if (device_of(s) == 0 || reported_[s]) continue;
        const uint64_t at = lost_at_[s].load(std::memory_order_acquire);
        if (at == kNotLost) continue;
        reported_[s] = true;
        out.push_back({slots[s].number, false, at});
    }
    if (set_.fatal() && !master_reported_) {
        master_reported_ = true;
        out.push_back({slots[map_.master()].number, true,
                       last_frame_.load(std::memory_order_acquire)});
    }
    return out;
}

std::string DeviceSetHost::loss_notice(const DeviceLoss& loss, uint32_t rate) {
    const std::string name = interface_name(loss.number);
    if (loss.master) {
        return name + ", the clock master, is gone: the transport stopped and every take was kept";
    }
    const uint64_t r = rate == 0 ? 1 : rate;
    const uint64_t ms = loss.frame * 1000 / r;
    char at[32];
    std::snprintf(at, sizeof at, "%02llu:%02llu:%02llu.%03llu",
                  static_cast<unsigned long long>(ms / 3600000),
                  static_cast<unsigned long long>(ms / 60000 % 60),
                  static_cast<unsigned long long>(ms / 1000 % 60),
                  static_cast<unsigned long long>(ms % 1000));
    return name + " lost at " + at + ": its tracks record silence from there and the take is kept";
}

bool DeviceSetHost::stop_after_master_loss(std::string& error) {
    if (!set_.fatal()) return false;
    const bool recording = session_.transport().state() == TransportState::Recording;
    if (recording) {
        if (!session_.stop(&error)) return false;
    } else {
        session_.stop_playback();
    }
    return recording;
}

}  // namespace sonora
