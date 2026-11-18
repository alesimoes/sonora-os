// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/fake_device_set.h"

#include <algorithm>
#include <utility>

namespace sonora::backend {

namespace {

constexpr int64_t kBillion = 1000000000;

DeviceState as_state(uint32_t v) { return static_cast<DeviceState>(v); }

}  // namespace

FakeDeviceSet::FakeDeviceSet(std::vector<FakeDeviceSpec> devices, uint32_t period)
    : specs_(std::move(devices)), period_(period) {}

std::vector<DeviceInfo> FakeDeviceSet::enumerate() {
    std::vector<DeviceInfo> out;
    for (const FakeDeviceSpec& s : specs_) out.push_back(s.info);
    number_devices(out);
    return out;
}

uint64_t FakeDeviceSet::device_clock(uint64_t master_frames, int64_t drift_ppb) {
    // Split so the product stays inside 64 bits for any session length.
    const uint64_t q = master_frames / kBillion;
    const uint64_t r = master_frames % kBillion;
    const uint64_t scale = static_cast<uint64_t>(kBillion + drift_ppb);
    return q * scale + r * scale / kBillion;
}

bool FakeDeviceSet::open(const DeviceSetConfig& config, ProcessCallback& master,
                         const std::vector<DeviceStream*>& followers, std::string& error) {
    if (open_ != nullptr) {
        error = "the device set is already open";
        return false;
    }
    error = device_set_config_problem(enumerate(), config);
    if (!error.empty()) return false;
    if (followers.size() != config.followers.size()) {
        error = "one stream per follower interface";
        return false;
    }
    std::vector<DeviceId> ids{config.master};
    ids.insert(ids.end(), config.followers.begin(), config.followers.end());
    std::unique_ptr<Open[]> opened(new Open[ids.size()]);
    for (std::size_t i = 0; i < ids.size(); ++i) {
        Open& d = opened[i];
        for (const FakeDeviceSpec& s : specs_) {
            if (s.info.id == ids[i]) d.spec = &s;
        }
        d.stream = i == 0 ? nullptr : followers[i - 1];
        if (i > 0 && d.stream == nullptr) {
            error = "a follower interface has no stream";
            return false;
        }
        d.in.assign(std::size_t{d.spec->info.in_channels} * period_, 0.0f);
        d.out.assign(std::size_t{d.spec->info.out_channels} * period_, 0.0f);
        for (uint32_t c = 0; c < d.spec->info.in_channels; ++c) {
            d.in_ptr.push_back(&d.in[std::size_t{c} * period_]);
        }
        for (uint32_t c = 0; c < d.spec->info.out_channels; ++c) {
            d.out_ptr.push_back(&d.out[std::size_t{c} * period_]);
        }
    }
    open_ = std::move(opened);
    count_ = static_cast<uint32_t>(ids.size());
    rate_ = config.required_rate;
    master_ = &master;
    return true;
}

bool FakeDeviceSet::activate(std::string& error) {
    if (open_ == nullptr) {
        error = "the device set is not open";
        return false;
    }
    for (uint32_t i = 0; i < count_; ++i) {
        open_[i].state.store(static_cast<uint32_t>(DeviceState::Running), std::memory_order_release);
    }
    active_ = true;
    started_ = true;
    return true;
}

void FakeDeviceSet::deactivate() noexcept {
    active_ = false;
    for (uint32_t i = 0; i < count_; ++i) {
        if (as_state(open_[i].state.load()) != DeviceState::Gone) {
            open_[i].state.store(static_cast<uint32_t>(DeviceState::Closed));
        }
    }
}

uint64_t FakeDeviceSet::frames(uint32_t device) const noexcept {
    return device < count_ ? open_[device].frames.load(std::memory_order_acquire) : 0;
}

uint32_t FakeDeviceSet::xruns(uint32_t device) const noexcept {
    return device < count_ ? open_[device].xruns.load(std::memory_order_acquire) : 0;
}

DeviceState FakeDeviceSet::state(uint32_t device) const noexcept {
    return device < count_ ? as_state(open_[device].state.load(std::memory_order_acquire))
                           : DeviceState::Closed;
}

void FakeDeviceSet::inject_xrun(uint32_t device) {
    if (device < count_) open_[device].drop_next = true;
}

uint64_t FakeDeviceSet::first_heard(uint32_t device) const {
    return device < count_ ? open_[device].heard : UINT64_MAX;
}

uint64_t FakeDeviceSet::delivered(uint32_t device) const {
    return device < count_ ? open_[device].delivered : 0;
}

void FakeDeviceSet::fill_capture(Open& d, uint64_t start) noexcept {
    std::fill(d.in.begin(), d.in.end(), 0.0f);
    const std::vector<uint64_t>& clicks = d.spec->clicks;
    const uint64_t lat = d.spec->in_latency;
    while (d.click < clicks.size() && clicks[d.click] + lat < start) ++d.click;
    while (d.click < clicks.size() && clicks[d.click] + lat < start + period_) {
        const std::size_t at = static_cast<std::size_t>(clicks[d.click] + lat - start);
        for (std::size_t c = 0; c < d.in_ptr.size(); ++c) d.in[c * period_ + at] = 1.0f;
        ++d.click;
    }
}

void FakeDeviceSet::note_heard(Open& d, uint64_t start) noexcept {
    if (d.heard != UINT64_MAX) return;
    for (uint32_t f = 0; f < period_; ++f) {
        for (const float* ch : d.out_ptr) {
            if (ch[f] != 0.0f) {
                d.heard = start + f + d.spec->out_latency;
                return;
            }
        }
    }
}

bool FakeDeviceSet::run_period(Open& d, uint64_t start, bool master) noexcept {
    if (start + period_ > d.spec->unplug_at) {
        d.state.store(static_cast<uint32_t>(DeviceState::Gone), std::memory_order_release);
        return false;
    }
    if (d.drop_next) {
        d.drop_next = false;
        d.xruns.fetch_add(1, std::memory_order_acq_rel);
        return true;
    }
    fill_capture(d, start);
    std::fill(d.out.begin(), d.out.end(), 0.0f);
    AudioBlock block{d.in_ptr.data(), static_cast<uint32_t>(d.in_ptr.size()),
                     d.out_ptr.data(), static_cast<uint32_t>(d.out_ptr.size()),
                     period_,     start,
                     0};
    if (master) {
        master_->process(block);
    } else {
        d.stream->transfer(block);
    }
    note_heard(d, start);
    return true;
}

bool FakeDeviceSet::step() noexcept {
    if (!active_ || state(0) != DeviceState::Running) return false;
    Open& m = open_[0];
    if (!run_period(m, master_frames_, true)) {
        fatal_why_ = "the clock master interface is gone";
        fatal_.store(true, std::memory_order_release);
        return false;
    }
    master_frames_ += period_;
    m.frames.store(master_frames_, std::memory_order_release);
    for (uint32_t i = 1; i < count_; ++i) {
        Open& d = open_[i];
        if (state(i) != DeviceState::Running) continue;
        const uint64_t clock = device_clock(master_frames_, d.spec->drift_ppb);
        d.frames.store(std::min(clock, d.spec->unplug_at), std::memory_order_release);
        const std::vector<uint32_t>& jitter = d.spec->jitter;
        for (;;) {
            const uint64_t late = jitter.empty() ? 0 : jitter[d.jitter % jitter.size()];
            if (d.delivered + period_ + late > clock) break;
            if (!run_period(d, d.delivered, false)) break;
            d.delivered += period_;
            ++d.jitter;
        }
    }
    return true;
}

}  // namespace sonora::backend
