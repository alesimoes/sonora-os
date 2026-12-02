// SPDX-License-Identifier: GPL-3.0-or-later
//
// Phase 2, the run-over kick (design 18.6): rushed pairs and kicks on the
// snare, with "on the body" and "too close to separate" as the severity.
#pragma once

#include <vector>

#include "synctracks/phase2/phase2_types.h"

namespace sonora::analyze::synctracks::phase2 {

// The close mic's audio by track id, for the "on the body" level test.
using AudioOf = std::function<const std::vector<float>*(std::uint64_t track)>;

std::vector<RunOver> find_runovers(const std::vector<DrumHit>& hits, const DrumGrid& grid, double rate, int beats_per_bar,
                                   const AudioOf& audio);

// The level test alone: RMS of the 20 ms before t over the 20 ms after,
// above 0.35 = the hit lands on the previous one's ring (4.3).
bool lands_on_body(const std::vector<float>& x, double t, double rate);

}  // namespace sonora::analyze::synctracks::phase2
