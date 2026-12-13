// SPDX-License-Identifier: GPL-3.0-or-later
//
// Session format 36 (ADR-0373): a Volume lane became an offset in dB on the
// strip's fader. A file older than 36 holds absolute levels, and a track may
// hold a VolumeTrim lane summed on top; the loader turns both into the one
// offset lane so the session sounds as it did.
#pragma once

#include <vector>

#include "sonora/model/model.h"

namespace sonora::model {

struct VolumeOffsetMigration {
    // The fader was at -inf under a lane, so no offset could reach the lane:
    // the fader is raised to the lane's loudest point (base_db) and the
    // offsets hang below it. Every mode that plays the lane sounds as it
    // did; Off then plays at base_db instead of silence.
    bool base_raised = false;
    float base_db = 0.0f;
};

// The offset lane that plays what `volume` (absolute dB, may be null) plus
// `trim` (relative dB, may be null) played over a fader at `fader_db`:
// offset(t) = volume(t) - fader + trim(t), breakpoints at the union of both
// lanes' frames (both are linear in dB between them, so the sum is exact),
// clamped to kMinOffsetDb..kMaxOffsetDb with a point where a segment
// crosses the bound. Empty when neither lane has a point.
std::vector<AutomationPoint> volume_offset_points(const AutomationLane* volume,
                                                  const AutomationLane* trim, float fader_db);

// Converts a strip's lanes in place: its Volume and VolumeTrim lanes become
// one Volume offset lane, sorted where Volume sorts; every other lane is
// left as it is. `fader_db` is the strip's static fader, raised when it was
// at -inf and `played` (see VolumeOffsetMigration). A strip whose lane was
// never heard (an aux return, the Master, a track in Off or Write) keeps its
// -inf fader: a fader at its floor is silence whatever the offset, as it was.
VolumeOffsetMigration migrate_volume_lanes(AutomationLanes& lanes, float& fader_db,
                                           bool played);

}  // namespace sonora::model
