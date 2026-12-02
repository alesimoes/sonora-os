// SPDX-License-Identifier: GPL-3.0-or-later
#include "loudness/loudness_histogram.h"

#include <algorithm>
#include <cmath>

namespace sonora::ui {

LoudnessHistogram LoudnessHistogram::from(const LoudnessHistory& history) {
    LoudnessHistogram h;
    for (std::size_t i = 0; i < history.size(); ++i) h.add(history.at(i).short_term);
    return h;
}

int LoudnessHistogram::binFor(float lufs) {
    if (!std::isfinite(lufs) || !(lufs > LoudnessHistory::kNone) || lufs < kMinLufs) return -1;
    return std::min(static_cast<int>((lufs - kMinLufs) / kBinLu), kBins - 1);
}

void LoudnessHistogram::add(float short_term_lufs) {
    const int bin = binFor(short_term_lufs);
    if (bin < 0) return;
    ++counts_[static_cast<std::size_t>(bin)];
    ++total_;
}

int LoudnessHistogram::maxCount() const { return *std::max_element(counts_.begin(), counts_.end()); }

float LoudnessHistogram::modeLufs() const {
    if (total_ == 0) return -200.0f;
    const auto top = std::max_element(counts_.begin(), counts_.end());
    return binCentre(static_cast<int>(top - counts_.begin()));
}

double LoudnessHistogram::fractionBetween(float low_lufs, float high_lufs) const {
    if (total_ == 0) return 0.0;
    int inside = 0;
    for (int b = 0; b < kBins; ++b) {
        const float c = binCentre(b);
        if (c >= low_lufs && c <= high_lufs) inside += counts_[static_cast<std::size_t>(b)];
    }
    return static_cast<double>(inside) / static_cast<double>(total_);
}

}  // namespace sonora::ui
