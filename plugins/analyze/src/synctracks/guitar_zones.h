// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Sync Tracks, guitars, revision 3 (brain/research/sync-tracks-guitar.md
// 00.3 and 00.4 rule 3): beating zones, activity phrases and the onsets that
// may start a piece. Compressed units only; nothing here runs on any other.
#include <utility>
#include <vector>

#include "synctracks/guitar_unit.h"
#include "synctracks/onsets.h"

namespace sonora::analyze::synctracks {

// 00.3: a maximal run of support-rejected onsets (session frames), each
// within 500 ms of the next, widened by 150 ms at both ends.
std::vector<std::pair<double, double>> beating_zones(std::vector<double> rejected, double rate);

// Marks `beating` (inside a zone, except a strength >= 0.5 onset in the
// widening), `phrase` (00.4: activity separated by >= 400 ms; one phrase
// when the floor is not trusted) and `no_cut` (rule 3 without the
// same-source condition, which needs the group: 00.5).
void mark_guitar_onsets(const std::vector<std::pair<double, double>>& zones, const Activity& activity, double level_hop,
                        double rate, std::vector<Onset>& onsets);

}  // namespace sonora::analyze::synctracks
