// SPDX-License-Identifier: GPL-3.0-or-later
//
// Whether a track's static mix values are what plays (ADR-0027 §3). Since
// ADR-0373 a Volume lane is an offset on gain_db, so the fader is heard in
// every mode: a tool that moves it moves whatever the lane plays with it.
#pragma once

#include "sonora/model/model.h"

namespace sonora::model {

inline const AutomationLane* track_lane(const TrackEdit& t, AutomationParam p) {
    for (const auto& l : t.automation)
        if (l && l->param == p && !l->points.empty()) return l.get();
    return nullptr;
}

inline bool fader_heard(const TrackEdit& /*t*/, const TrackMix& /*m*/) { return true; }

// What silences the track: the static mute only. A Mute lane is saved,
// undone and replicated, not yet played (ADR-0027 §9; the plan builder copies
// only Volume and Pan lanes), so it is not consulted.
inline bool muted_as_heard(const TrackEdit& /*t*/, const TrackMix& m) { return m.mute; }

}  // namespace sonora::model
