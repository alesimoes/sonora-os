// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The planner the engine runs for Combine to Stereo and Split to Mono
// (ADR-0279 sections 3 to 5): a Compound of existing leaves, so undo,
// autosave and the replicas need nothing new. Command thread only.

#include "sonora/model/stereo_combine.h"

namespace sonora::model {

class ModelStereoPlanner final : public StereoPlanner {
public:
    StereoPlan plan_combine(const Snapshot& session, Id left_track, Id right_track) const override;
    StereoPlan plan_split(const Snapshot& session, Id stereo_track) const override;
};

// Which of two tracks is the left side: the one whose name carries the left
// marker ("Keys L"), else the upper one in display order. False when either
// is not a track of `session` or both are the same.
bool order_stereo_sides(const Snapshot& session, Id a, Id b, Id& left, Id& right);

// The partner of `track` by the names' side markers (find_stereo_partners
// over the display order); false when its name pairs with none.
bool find_stereo_partner(const Snapshot& session, Id track, Id& left, Id& right);

}  // namespace sonora::model
