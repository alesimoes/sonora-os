// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Range clip gain (ADR-0363 section 5): change the clip gain of every audio
// region a range covers on N tracks, only inside the range, as one Compound
// of SetRegionGain. A region wholly inside takes the change on its gain_db; a
// region the range cuts gets it on its gain line, inside the range only, with
// short ramps at the cut edges so the step does not click. Command thread
// only: it allocates.

#include <string>
#include <vector>

#include "sonora/model/model.h"
#include "sonora/model/operations.h"

namespace sonora::model {

struct RangeGainRequest {
    std::vector<Id> tracks;   // audio tracks; a MIDI track is refused
    Frames from = 0;
    Frames to = 0;            // exclusive
    float db = 0.0f;          // the change, or the level when `absolute`
    // Absolute: a whole region's gain_db becomes `db`, and a cut region plays
    // `db` plus its own line inside the range. Relative: `db` is added.
    bool absolute = false;
    Frames ramp = 0;          // at each cut edge, inside the range; shrunk to fit
};

struct RangeGainPlan {
    Compound compound;        // empty when refused or when no region is in range
    std::size_t clamped = 0;  // regions whose gain hit kMinGainDb or kMaxGainDb
    std::string refusal;      // empty when the plan may be submitted
};

// Refused whole, never truncated: from >= to, a negative ramp, a non-finite
// db, more than kMaxCompoundMembers regions, a line past kMaxGainPoints, an
// unknown or MIDI track.
RangeGainPlan plan_range_clip_gain(const Snapshot& session, const RangeGainRequest& request);

}  // namespace sonora::model
