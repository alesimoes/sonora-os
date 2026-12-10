// SPDX-License-Identifier: GPL-3.0-or-later
//
// Whether a track's static mix values are what plays (ADR-0027 §3, §8). A
// Volume lane replaces gain_db in Read, Touch and Latch until touched, and in
// Trim and WriteTrim, which play the volume lane as Read (their fader is the
// trim fader, not gain_db). Off and Write play the fader itself: Write plays
// the live values while it writes them. A tool that moves a static value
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
    return m.automation == AutomationMode::Off || m.automation == AutomationMode::Write ||
           track_lane(t, AutomationParam::Volume) == nullptr;
}

// What silences the track: the static mute only. A Mute lane is saved,
// undone and replicated, not yet played (ADR-0027 §9; the plan builder copies
// only Volume, Pan and VolumeTrim lanes), so it is not consulted.
inline bool muted_as_heard(const TrackEdit& /*t*/, const TrackMix& m) { return m.mute; }

}  // namespace sonora::model
