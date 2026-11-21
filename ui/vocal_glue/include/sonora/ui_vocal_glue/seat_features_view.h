// SPDX-License-Identifier: GPL-3.0-or-later
//
// The nine Seat feature rows (spec 2.3, 2.4) from the analyzer's features and
// the tolerances that judge them. The verdicts are the analyzer's own
// (seat_residuals / verdict_for): the window never re-judges a number, and a
// feature that was not measured reads "not measured", never a zero.
#pragma once

#include <vector>

#include "sonora/analyze/chain_proposal.h"
#include "sonora/analyze/vocal_seat_features.h"
#include "sonora/ui_vocal_glue/vocal_glue_view.h"

namespace sonora::ui_vocal_glue {

constexpr int kSeatFeatureCount = 9;

// Always nine rows in the spec's order. `residuals` supplies the analyzer's
// notes (matched by field name). The ducking row is judged only when
// `ducking_judged`; otherwise it reads "off, not judged".
std::vector<FeatureRowView> build_feature_rows(const analyze::VocalSeatFeatures& f,
                                               const analyze::VocalSeatTolerances& t,
                                               const std::vector<analyze::FeatureResidual>& residuals,
                                               bool ducking_judged);

}  // namespace sonora::ui_vocal_glue
