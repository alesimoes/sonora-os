// SPDX-License-Identifier: GPL-3.0-or-later
//
// The verdict rules of docs/design/guitar-rebuild.md section 2.5, with the
// owner's decision of 2026-12-15: WITHIN or BEYOND, no intermediate zone, and
// the fizz ceiling is zero dB over the target.
#pragma once

#include "sonora/ui_guitar_rebuild/rebuild_view.h"

namespace sonora::ui_guitar_rebuild {

inline constexpr double kRegionToleranceDb = 1.5;
inline constexpr double kIndexLimitDb = 1.0;
inline constexpr double kLoudnessLimitLu = 0.5;
inline constexpr double kMonoCorrelationMin = 0.80;

// Low to bite: |after - target| <= 1.5 dB. Fizz is a ceiling: after <= target.
Verdict region_verdict(bool ceiling, double after_db, double target_db);
// Mud and harsh: at or below +1.0 dB.
Verdict index_verdict(double value_db);

}  // namespace sonora::ui_guitar_rebuild
