// SPDX-License-Identifier: GPL-3.0-or-later
//
// The kit presets' per-hit rule (design 18.5) and the run-over resolution
// (18.6), as wanted shifts in whole frames. No audio here: the pieces and
// joins that realise the shifts are kit_pieces.h's.
#pragma once

#include <cstdint>
#include <vector>

#include "synctracks/phase2/kit_types.h"

namespace sonora::analyze::synctracks {

// e = hit - grid for every hit; the hits beyond the scan (or in an unusable
// window) are marked and get no shift. The scan is min(scan_ms, 0.45 *
// spacing), as 6.8.
void kit_errors(const KitInput& in, const KitSettings& s, KitPlan& plan);

// The shift the preset gives a hit of deviation `e` (frames) in a window of
// scatter `scatter` (frames); 0 when the hit stays. Minimal moves only
// |e| > max(15 ms, 2.5 s_j), to the edge: e' = sign(e) * tolerance.
std::int64_t kit_rule_shift(double e, double scatter, KitPreset preset, const KitSettings& s);

// The second attack starts within too_close_ms of the first one's end:
// no join fits between them (18.6).
bool kit_too_close(const KitInput& in, const KitRunOver& r, const KitSettings& s);

// Applies the preset to every hit not already marked, then the run-overs:
// the hit further from its grid position moves by the Minimal rule (both if
// both are out of tolerance); a pair too close to separate is left and both
// its hits are pinned at 0 so no cut falls between them.
void kit_rule_shifts(const KitInput& in, const KitSettings& s, KitPlan& plan);

}  // namespace sonora::analyze::synctracks
