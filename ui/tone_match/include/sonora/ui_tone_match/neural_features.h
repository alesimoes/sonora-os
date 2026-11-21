// SPDX-License-Identifier: GPL-3.0-or-later
//
// The result rows of the neural fit: each feature's residual, its gate and
// its verdict chip, and the badge the whole result earns (spec section 2,
// ADR-0324 section 4). The analyzer measures; the window never improves a
// word. A row that passed with a residual over its own gate is shown as
// missed, a feature the window has no gate table for can only be WITHIN or
// BEYOND, and the badge is the lowest tier any row reached, capped by the
// mode's ceiling and by the tier the analyzer itself reported.
#pragma once

#include <string>
#include <vector>

#include "sonora/analyze/tonematch_neural.h"
#include "sonora/ui_tone_match/neural_view.h"

namespace sonora::ui_tone_match {

TierKind tier_of(sonora::tonematch::Tier t) noexcept;
TierKind ceiling_of(NeuralMode m) noexcept;
NeuralMode mode_of(sonora::tonematch::Mode m) noexcept;
sonora::tonematch::Mode contract_mode(NeuralMode m) noexcept;

BadgeView make_badge(TierKind t);
// "Exact capture", "Matched", "Approximate", "Not reached" (sentence case, for status lines).
std::string tier_word(TierKind t);

struct Judged {
    std::vector<FeatureRowView> rows;
    TierKind badge = TierKind::NotReached;
    int below_approximate = 0;  // rows that reached no tier
};

Judged judge_features(const analyze::TonematchNeuralReport& report);

}  // namespace sonora::ui_tone_match
