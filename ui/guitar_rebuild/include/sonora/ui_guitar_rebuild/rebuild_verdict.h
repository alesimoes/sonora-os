// SPDX-License-Identifier: GPL-3.0-or-later
//
// The verdict rules of docs/design/guitar-rebuild.md section 2.5, with the
// owner's decisions of 2026-12-15: WITHIN or BEYOND, no intermediate zone, and
// the limit is the user's tolerance, which also lifts the fizz ceiling.
#pragma once

#include "sonora/ui_guitar_rebuild/rebuild_view.h"

namespace sonora::ui_guitar_rebuild {

inline constexpr double kIndexLimitDb = 1.0;
inline constexpr double kLoudnessLimitLu = 0.5;
inline constexpr double kMonoCorrelationMin = 0.80;

// Low to bite: |after - target| <= tolerance. Fizz is a ceiling: after <=
// target + tolerance (owner, 2026-12-15).
Verdict region_verdict(bool ceiling, double after_db, double target_db, double tolerance_db);
// Mud and harsh: at or below +1.0 dB.
Verdict index_verdict(double value_db);

}  // namespace sonora::ui_guitar_rebuild
