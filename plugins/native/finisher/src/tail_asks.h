// SPDX-License-Identifier: GPL-3.0-or-later
//
// The section 19 parameters (ADR-0356) read into the tails' asks, kept out of
// processor.cpp. `value(i)` is the processor's raw parameter value: each
// stage ramps a change itself, so no smoother sits in front of it. Classic
// asks neutral (the default-constructed asks): it never runs these stages.
#pragma once

#include <cstdint>

#include "master_tail.h"
#include "sonora/native/finisher.h"
#include "track_tail.h"

namespace sonora::finisher {

inline modern::HighCutSlope slope_of(float v) noexcept {
    return static_cast<modern::HighCutSlope>(v < 0.5f ? 0u : (v < 1.5f ? 1u : 2u));
}

// The Master's asks after the matches: the guard whatever the engine, the
// Modern stages only in Modern. `ceiling_db` is the smoothed true-peak ceiling.
template <class Value>
MasterTail::Asks read_master_asks(bool modern, Value value, double ceiling_db) noexcept {
    namespace p = native::finisher_params;
    MasterTail::Asks a;
    a.guard_on = value(p::kGuard) > 0.5f;
    a.ceiling_db = ceiling_db;
    if (!modern) return a;
    a.tilt = value(p::kMasterTilt), a.trim_db = value(p::kMasterTrim), a.loud = value(p::kMasterLoud);
    a.air.db = value(p::kMasterAir);
    a.air.hz = value(p::kMasterAirHz);
    a.air.cut = {value(p::kMasterHicutHz), slope_of(value(p::kMasterHicutSlope))};
    for (std::uint32_t n = 0; n < modern::kNoteCount; ++n) {
        const std::uint32_t i = p::kMasterNote1Hz + 3 * n;
        a.notes.notes[n] = {value(i), value(i + 1), value(i + 2)};
    }
    return a;
}

template <class Value>
TrackTail::Asks read_track_s19(bool modern, Value value) noexcept {
    namespace p = native::finisher_params;
    TrackTail::Asks a;
    if (!modern) return a;
    a.width = {value(p::kTrackMonoHz), value(p::kTrackWidthHz), value(p::kTrackWidthLow), value(p::kTrackWidthHigh)};
    a.cut = {value(p::kTrackHicutHz), slope_of(value(p::kTrackHicutSlope))};
    return a;
}

}  // namespace sonora::finisher
