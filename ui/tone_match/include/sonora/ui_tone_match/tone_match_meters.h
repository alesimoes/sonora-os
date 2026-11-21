// SPDX-License-Identifier: GPL-3.0-or-later
//
// The five meters of the Tone Match window from the report's residuals
// (spec 2.3, 2.4). Each meter groups the residual rows of one feature
// family and shows the worst of them; expanded, every row shows its own
// value and tolerance. Verdicts are the analyzer's own (verdict_for): the
// window never re-judges a number.
#pragma once

#include <vector>

#include "sonora/analyze/chain_proposal.h"
#include "sonora/ui_tone_match/tone_match_view.h"

namespace sonora::ui_tone_match {

constexpr int kMeterCount = 5;

// Spectrum, Cab, Distortion, Dynamics, Fizz, always all five, in this
// order. A meter with no residual row (every value invalid, or a search
// that has not measured yet) reads "not measured" and is never a zero.
std::vector<MeterView> build_meters(const std::vector<analyze::FeatureResidual>& residuals, bool best_so_far,
                                    bool greyed);

// Meters whose tone is Within.
int count_within(const std::vector<MeterView>& meters);
// Meters that are measured and not Within.
int count_not_within(const std::vector<MeterView>& meters);

Tone tone_of(analyze::Verdict v) noexcept;

}  // namespace sonora::ui_tone_match
