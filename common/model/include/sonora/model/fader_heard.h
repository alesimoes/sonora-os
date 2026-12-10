// SPDX-License-Identifier: GPL-3.0-or-later
//
// Whether a track's static mix values are what plays (ADR-0027 §3, §8). In
// every automation mode but Off a lane replaces its static value: Read,
// Touch and Latch play it until touched, Trim plays the volume lane as Read
// (its fader is the trim fader, not gain_db), and Write and WriteTrim fall
// back to Latch and Trim after a pass. A tool that moves a static value
// under a lane changes nothing heard, so it asks here first.
#pragma once

#include "sonora/model/model.h"

namespace sonora::model {

inline const AutomationLane* track_lane(const TrackEdit& t, AutomationParam p) {
    for (const auto& l : t.automation)
        if (l && l->param == p && !l->points.empty()) return l.get();
    return nullptr;
}

// False when gain_db sits under a Volume lane that plays instead.
inline bool fader_heard(const TrackEdit& t, const TrackMix& m) {
    return m.automation == AutomationMode::Off ||
           track_lane(t, AutomationParam::Volume) == nullptr;
}

// Muted for the whole session: the static mute, or with a Mute lane that
// plays, every point of it (a lane that unmutes anywhere is heard there).
inline bool muted_as_heard(const TrackEdit& t, const TrackMix& m) {
    const AutomationLane* lane = track_lane(t, AutomationParam::Mute);
    if (m.automation == AutomationMode::Off || lane == nullptr) return m.mute;
    for (const AutomationPoint& p : lane->points)
        if (p.value < 0.5f) return false;
    return true;
}

}  // namespace sonora::model
