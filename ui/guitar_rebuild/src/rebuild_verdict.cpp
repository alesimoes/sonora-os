// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_guitar_rebuild/rebuild_verdict.h"

#include <cmath>

namespace sonora::ui_guitar_rebuild {

Verdict region_verdict(bool ceiling, double after_db, double target_db, double tolerance_db) {
    if (ceiling) return after_db <= target_db + tolerance_db ? Verdict::Within : Verdict::Beyond;
    return std::fabs(after_db - target_db) <= tolerance_db ? Verdict::Within : Verdict::Beyond;
}

Verdict index_verdict(double value_db) { return value_db <= kIndexLimitDb ? Verdict::Within : Verdict::Beyond; }

}  // namespace sonora::ui_guitar_rebuild
