// SPDX-License-Identifier: GPL-3.0-or-later
//
// The drum meters of the Tone Match Drum window from the chain's residuals
// (docs/design/tone-match-drum.md section 4.1): Attack, Body, Sub or Click,
// Wires and Ring (snare), Decay, Spectrum, Saturation. Each meter groups the
// rows of one family and shows the worst of them; the verdicts are the
// analyzer's own, never re-judged here. A meter with no row reads
// "not measured", never a zero.
#pragma once

#include <vector>

#include "sonora/analyze/chain_proposal.h"
#include "sonora/analyze/instrument_profile.h"
#include "sonora/ui_tone_match/tone_match_view.h"

namespace sonora::ui_tone_match {

// The meters of `cls` in order (kick 7, snare 7); an empty list for guitar.
std::vector<MeterView> build_drum_meters(analyze::InstrumentClass cls,
                                         const std::vector<analyze::FeatureResidual>& residuals,
                                         bool best_so_far, bool greyed);

}  // namespace sonora::ui_tone_match
