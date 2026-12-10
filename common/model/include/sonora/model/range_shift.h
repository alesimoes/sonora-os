// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Range nudge and drag (ADR-0363 section 4): every audio region inside
// [from, to) on N tracks moves by the same delta, as one Compound. A region
// the range cuts is split at the range's edge first and only its inside part
// moves, so the tracks stay aligned with each other and nothing outside the
// range is carried along. A planner over existing operations (SplitRegion,
// MoveRegion), its own header so operations.h does not grow. Command thread
// only: it allocates.

#include <string>
#include <vector>

#include "sonora/model/model.h"
#include "sonora/model/operations.h"

namespace sonora::model {

struct RangeShiftRequest {
    std::vector<Id> tracks;   // audio tracks; a MIDI track is refused
    Frames from = 0;
    Frames to = 0;            // exclusive
    Frames delta = 0;         // later when positive
};

struct RangeShiftPlan {
    Compound compound;        // empty when refused or when nothing is in range
    Id next_id = 0;           // the first id the plan did not reserve
    std::size_t moved = 0;    // the regions (or inside parts) that move
    std::string refusal;      // empty when the plan may be submitted
};

// Ids are reserved strictly increasing from `next_id`: first every split's
// new_right_id, in member order, then one split_right_id per move whether or
// not the move needs it (a moved part landing inside a neighbour). Moves run
// in the delta's direction so no moved part lands on one still to move.
// Refused whole, never truncated: a delta that takes a part before frame 0,
// more than kMaxCompoundMembers members, an unknown or MIDI track.
RangeShiftPlan plan_range_shift(const Snapshot& session, const RangeShiftRequest& request,
                                Id next_id);

}  // namespace sonora::model
