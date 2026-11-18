// SPDX-License-Identifier: GPL-3.0-or-later
//
// One clock domain (ADR-0289 §2): the master device drives the period and
// every follower is brought to its clock. The engine's master callback calls
// process() first in each period; after it, input(k, c) is follower k's
// channel c at the master's clock. Built on the control thread, which owns
// it; the DeviceSet it reads is injected, so tests step a FakeDeviceSet.
//
// Arming is refused until every follower is Locked or Pinned (can_arm).
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "sonora/audio_device_set.h"
#include "sonora/clock_domain/follower_input.h"
#include "sonora/rt.h"

namespace sonora::clock_domain {

struct ClockDomainConfig {
    // Input channels of each follower, config.followers order.
    std::vector<uint32_t> follower_channels;
    uint32_t max_period = 1024;
    uint32_t ring_periods = 4;
    ServoConfig servo;
};

class ClockDomain {
public:
    // `devices` must outlive the domain; it is only read (frames, state).
    ClockDomain(const backend::DeviceSet& devices, const ClockDomainConfig& config);

    // For DeviceSet::open: followers[k] is follower k's stream.
    std::vector<backend::DeviceStream*> streams();

    // The master's audio thread, once per period, before anything reads
    // input(). A period longer than max_period is refused: every follower
    // is silent for it (FollowerInput::oversize_periods counts it).
    void process(uint64_t master_frame, uint32_t nframes) noexcept SONORA_RT;
    // Backs min(nframes, max_period) frames; max_period is the most the
    // session reads, since a longer period is refused at open.
    const float* input(uint32_t follower, uint32_t channel) const noexcept SONORA_RT;

    // Control thread, after DeviceSet::activate(): empty when the master's
    // period fits max_period, else why the domain cannot run. Allocates.
    std::string open_refusal() const;

    uint32_t follower_count() const noexcept { return static_cast<uint32_t>(followers_.size()); }
    FollowerInput& follower(uint32_t k) noexcept { return *followers_[k]; }
    const FollowerInput& follower(uint32_t k) const noexcept { return *followers_[k]; }

    // Control thread: ADR-0125 says follower k and the master run on one
    // clock (both locked to the same external source). S5 wires it.
    void set_shared_clock(uint32_t follower, bool shared) noexcept;

    // Control thread. Empty when every follower is Locked or Pinned; else
    // the refusal the operator sees, naming the interface; open_refusal()
    // first. Allocates.
    std::string arm_refusal() const;

private:
    const backend::DeviceSet& devices_;
    const uint32_t max_period_;
    std::vector<std::unique_ptr<FollowerInput>> followers_;
};

}  // namespace sonora::clock_domain
