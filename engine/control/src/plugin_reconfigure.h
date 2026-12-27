// SPDX-License-Identifier: GPL-3.0-or-later
//
// Settings a plug-in reads only when it is activated (quality, look-ahead,
// the crossover count: descriptor.json "reconfigures"), and when a changed
// one is applied to a chain that plays (ADR-0237, amendment of 2026-12-27).
// No host and no clock of its own: time is passed in. Control thread only.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sonora/plugin/probe_record.h"

namespace sonora {

// The dense indices of the parameters `descriptor_json` flags, matched as
// its other hints are: by id against the key (an LV2 symbol is that id),
// else by name (a VST3 key is a number). Empty for a plug-in without a
// descriptor, or one that does not parse.
std::vector<uint32_t> reconfiguring_params(const std::string& descriptor_json,
                                           const std::vector<plugin::probe::Param>& params);

// How long a re-created chain runs unheard, beside the one it replaces and
// on top of its latency, so detectors and filters are where the old ones
// are: 100 ms.
uint32_t reconfigure_settle_frames(uint32_t sample_rate);

// One such parameter as a host was activated with it; `def` is what the
// document means when it does not name the key.
struct PreparedValue {
    std::string key;
    float def = 0.f;
    float value = 0.f;
};

// Decides when the wanted values, which differ from those the running host
// was prepared with, are applied: once they have stood still for kSettleMs,
// so a dragged or scrolled control costs one new host, not one per step.
// Values whose host would not start are not tried again until they change.
class ReconfigureGate {
public:
    static constexpr uint64_t kSettleMs = 150;
    using Values = std::vector<float>;

    bool waiting(const Values& prepared, const Values& wanted) const;
    // Asked every turn; true from the turn the wait is over until restart(),
    // reset() or another value.
    bool due(const Values& prepared, const Values& wanted, uint64_t now_ms);
    // The wait begins again at the next due().
    void restart() { counting_ = false; }
    void fail(const Values& wanted);
    void reset();

private:
    Values wanted_, failed_values_;
    uint64_t since_ms_ = 0;
    bool counting_ = false;
    bool failed_ = false;
};

}  // namespace sonora
