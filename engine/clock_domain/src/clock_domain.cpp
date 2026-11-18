// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/clock_domain/clock_domain.h"

namespace sonora::clock_domain {

ClockDomain::ClockDomain(const backend::DeviceSet& devices, const ClockDomainConfig& config)
    : devices_(devices), max_period_(config.max_period) {
    for (const uint32_t channels : config.follower_channels) {
        FollowerConfig fc;
        fc.channels = channels;
        fc.max_period = config.max_period;
        fc.ring_periods = config.ring_periods;
        fc.servo = config.servo;
        followers_.push_back(std::make_unique<FollowerInput>(fc));
    }
}

std::vector<backend::DeviceStream*> ClockDomain::streams() {
    std::vector<backend::DeviceStream*> out;
    for (auto& f : followers_) out.push_back(&f->stream());
    return out;
}

void ClockDomain::process(uint64_t master_frame, uint32_t nframes) noexcept {
    for (std::size_t k = 0; k < followers_.size(); ++k) {
        FollowerInput& f = *followers_[k];
        const uint32_t device = static_cast<uint32_t>(k + 1);
        if (devices_.state(device) == backend::DeviceState::Gone) {
            if (f.lock_state() != LockState::Gone) f.gone();
            continue;
        }
        f.pull(master_frame, devices_.frames(device), nframes);
    }
}

const float* ClockDomain::input(uint32_t follower, uint32_t channel) const noexcept {
    if (follower >= followers_.size()) return nullptr;
    const FollowerInput& f = *followers_[follower];
    return channel < f.channels() ? f.channel(channel) : nullptr;
}

void ClockDomain::set_shared_clock(uint32_t follower, bool shared) noexcept {
    if (follower < followers_.size()) followers_[follower]->set_shared_clock(shared);
}

std::string ClockDomain::open_refusal() const {
    const uint32_t period = devices_.buffer_frames();
    if (period <= max_period_) return {};
    return "cannot run the interfaces: the clock master's period of " + std::to_string(period) +
           " frames is longer than the " + std::to_string(max_period_) + " the clock domain was built for";
}

std::string ClockDomain::arm_refusal() const {
    std::string why = open_refusal();
    if (!why.empty()) return why;
    for (std::size_t k = 0; k < followers_.size(); ++k) {
        const LockState s = followers_[k]->lock_state();
        if (s == LockState::Locked || s == LockState::Pinned) continue;
        // Follower k is device k + 1; the master is Interface 1 only by
        // default, so name it by its place in the set.
        const std::string which = "follower interface " + std::to_string(k + 1);
        if (s == LockState::Gone) return "cannot record: " + which + " is gone";
        return "cannot record: " + which + " is not locked to the clock master yet";
    }
    return {};
}

}  // namespace sonora::clock_domain
