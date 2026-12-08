// SPDX-License-Identifier: GPL-3.0-or-later
// Stub until slice D2 of ADR-0360 lands the target contour.
#include "sonora/pitch/target_contour.h"

namespace sonora::pitch {

bool target_contour(const VoiceAnalysis&, const api::TuneSpec&, TargetContour&, std::string& why) {
    why = "the target contour is not built yet (ADR-0360 slice D2)";
    return false;
}

RenderCurves curves_from_target(const TargetContour& target) {
    const std::size_t length = target.hop * (target.target_cents.empty() ? 0 : target.target_cents.size() - 1);
    return unit_curves(target.rate, target.hop, length);
}

}  // namespace sonora::pitch
