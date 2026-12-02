// SPDX-License-Identifier: GPL-3.0-or-later
#include "loudness/dynamics_history.h"

#include <algorithm>

namespace sonora::ui {

DynamicsSeries dynamics_series(const LoudnessHistory& history, int period_sec, int cells) {
    DynamicsSeries out;
    if (cells <= 0 || period_sec <= 0) return out;
    out.short_term.assign(static_cast<std::size_t>(cells), -200.0f);
    out.range_lu.assign(static_cast<std::size_t>(cells), -1.0f);
    const int total = std::min(period_sec * 1000 / LoudnessHistory::kPeriodMs, LoudnessHistory::kCapacity);
    const int have = static_cast<int>(history.size());
    bool seen = false;
    for (int c = 0; c < cells; ++c) {
        // Samples [from, to) counted back from the newest; column 0 is the oldest.
        const int from = c * total / cells;
        const int to = (c + 1) * total / cells;
        double sum = 0.0;
        int n = 0;
        bool range_set = false;
        const std::size_t col = static_cast<std::size_t>(cells - 1 - c);
        for (int back = from; back < to; ++back) {
            const int at = have - 1 - back;
            if (at < 0) break;
            const HistorySample& s = history.at(static_cast<std::size_t>(at));
            if (s.short_term > LoudnessHistory::kNone) {
                sum += static_cast<double>(s.short_term);
                ++n;
            }
            // The newest valid LRA of the column wins; none counts without an
            // integrated reading, because the range is 0 until the gate opens.
            if (!range_set && s.integrated > LoudnessHistory::kNone) {
                out.range_lu[col] = s.range_lu;
                range_set = true;
            }
        }
        if (n == 0) continue;
        const float mean = static_cast<float>(sum / n);
        out.short_term[col] = mean;
        out.low = seen ? std::min(out.low, mean) : mean;
        out.high = seen ? std::max(out.high, mean) : mean;
        seen = true;
    }
    return out;
}

}  // namespace sonora::ui
