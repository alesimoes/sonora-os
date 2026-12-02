// SPDX-License-Identifier: GPL-3.0-or-later
//
// Phase 2's input: every audio track of the session's units rendered on its
// own (roles are per track, 18.1), members summed to mono. The CLI and the
// window's runner share it.
#pragma once

#include <string>
#include <vector>

#include "synctracks/phase2/phase2_types.h"
#include "synctracks/sync_pipeline.h"

namespace sonora::analyze::synctracks::phase2 {

// One single-track UnitSpec per track of `units`, named after its unit
// (with " #n" for the n-th track of a unit of several).
// `name_of` (may be empty) gives a track's own name, which the role test
// uses as a tie-break hint; a grouped unit's name says nothing per drum.
using TrackNameOf = std::function<std::string(std::uint64_t)>;
std::vector<UnitSpec> per_track_specs(const std::vector<UnitSpec>& units, const TrackNameOf& name_of = {});

// Moves the kit's tracks out of their units into one unit "Kit" (in the
// order of `kit_ids`, which the kit stage requires: one cut serves every
// mic, 18.1); units left empty are dropped. Ids not in any unit are ignored.
void kit_as_one_unit(std::vector<UnitSpec>& units, const std::vector<std::uint64_t>& kit_ids);

// Renders them. False with `error` set when one fails; `cancel` may be null.
bool render_drum_inputs(UnitRenderer& renderer, const std::vector<UnitSpec>& units, const std::atomic<bool>* cancel,
                        std::vector<DrumTrackInput>& out, std::string& error, const TrackNameOf& name_of = {});

}  // namespace sonora::analyze::synctracks::phase2
