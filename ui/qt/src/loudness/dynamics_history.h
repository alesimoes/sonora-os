// SPDX-License-Identifier: GPL-3.0-or-later
//
// The dynamics graph (ADR-0354 section 6): the short-term loudness and the
// running loudness range over time, cut from the history into `cells` columns
// covering the last `period_sec` seconds, oldest first. A column with no
// measurement says so (-200, and -1 for the range) so the graph leaves a gap
// instead of drawing silence.
#pragma once

#include <vector>

#include "loudness/loudness_history.h"

namespace sonora::ui {

struct DynamicsSeries {
    std::vector<float> short_term;   // mean LUFS of the column, -200 for none
    std::vector<float> range_lu;     // the last LRA in the column, -1 for none
    // The short-term values' extent, -200 both when nothing was measured.
    float low = -200.0f;
    float high = -200.0f;
    bool any() const { return high > LoudnessHistory::kNone; }
};

DynamicsSeries dynamics_series(const LoudnessHistory& history, int period_sec, int cells);

}  // namespace sonora::ui
