// SPDX-License-Identifier: GPL-3.0-or-later
//
// From a Finisher's published telemetry to the tips engine's Snapshot
// (sonora/finisher/tips.h). An editor reads each instance's telemetry
// block (the master's and every Finisher Track's), turns each into a
// Snapshot with this, and calls make_tips(): that is how the tracks feed
// the master's tips. Message thread: it builds strings.
#pragma once

#include <cstdint>
#include <string>

#include "sonora/finisher/tips.h"
#include "sonora/native/finisher_telemetry.h"

namespace sonora::native::finisher_ui {

// meters: kMeterCount values by slot. applied, excess: kPoints values each
// (curves kCurveApplied and kCurveExcess). name: the track's name, empty
// for the master. profile: the id of the profile in use.
inline finisher::Snapshot make_snapshot(const float* meters, const float* applied, const float* excess,
                                        bool master, bool stereo, std::string name, std::string profile) {
    finisher::Snapshot s;
    s.name = std::move(name);
    s.profile = std::move(profile);
    s.master = master;
    s.stereo = stereo;
    for (std::uint32_t b = 0; b < kPoints; ++b) {
        s.applied_db[b] = applied[b];
        s.excess_db[b] = excess[b];
    }
    s.balance_db = meters[kMeterBalance];
    s.width_db = meters[kMeterWidth];
    s.open_db = meters[kMeterOpen];
    s.reduction_db = meters[kMeterGr];
    s.sat_percent = meters[kMeterSat];
    return s;
}

}  // namespace sonora::native::finisher_ui
