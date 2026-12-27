// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where a clip's gain line runs on its row (ADR-0387 section 6), read by the
// scene that draws it and by the mouse that drags it: +12 dB at the top of
// the waveform area, -36 dB at the bottom.
#pragma once

#include <algorithm>

#include "theme.h"

namespace sonora::ui {

inline constexpr double kGainTopDb = 12.0, kGainBottomDb = -36.0;
// A lower waveform area still draws the line, but gives no value beside it
// and no grip: there the clip's own drags need every pixel.
inline constexpr double kGainGripMinHeight = 40.0;
inline constexpr double kGainGripPx = 2.5;

struct ClipGainArea {
    double top = 0, height = 0;
    bool grips() const { return height >= kGainGripMinHeight; }
    double db_per_px() const { return (kGainTopDb - kGainBottomDb) / height; }
    double y_of(double db) const {
        const double c = std::clamp(db, kGainBottomDb, kGainTopDb);
        return top + (kGainTopDb - c) / (kGainTopDb - kGainBottomDb) * height;
    }
};

// The waveform area of a clip on a row, as tl::wave_area lays it out.
inline ClipGainArea clip_gain_area(double row_top, double row_height) {
    constexpr double kInset = 2.0;
    const double h = row_height - 2 * kInset;
    const double band = std::min<double>(theme::kRegionNameBand, h / 3);
    return {row_top + kInset + band + 1, h - band - 2};
}

}  // namespace sonora::ui
