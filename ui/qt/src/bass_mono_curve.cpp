// SPDX-License-Identifier: GPL-3.0-or-later
#include "bass_mono_curve.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>

namespace sonora::ui {
namespace {

using Cx = std::complex<double>;

struct Pair {
    Cx low, high;
};

// Low and high legs of the side crossover at s = j x, as the processor builds
// them (ADR-0382 section 2). 12: Linkwitz-Riley 2 with the high leg inverted,
// both legs through a first-order all-pass; 18: third-order Butterworth, no
// inversion; 24: Linkwitz-Riley 4. The widths sum them, so only their phase
// relation matters to the magnitude drawn.
Pair branches(int slope_db, double x) {
    const Cx s(0.0, x);
    const Cx one(1.0, 0.0);
    switch (slope_db) {
        case 6: return {one / (one + s), s / (one + s)};
        case 12: {
            const Cx d = (one + s) * (one + s);
            const Cx ap = (one - s) / (one + s);
            return {ap / d, -ap * (s * s) / d};
        }
        case 18: {
            const Cx b = s * s * s + 2.0 * s * s + 2.0 * s + one;
            return {one / b, (s * s * s) / b};
        }
        default: {
            const Cx e = s * s + std::sqrt(2.0) * s + one;
            const Cx d = e * e;
            return {one / d, (s * s * s * s) / d};
        }
    }
}

}  // namespace

int bass_mono_slope_db(int step) { return 6 * (std::clamp(step, 0, kBassMonoSlopes - 1) + 1); }

BassMonoSettings bass_mono_from_positions(double freq_pos, int slope_step, double low_pos, double high_pos) {
    BassMonoSettings s;
    const double f = std::clamp(freq_pos, 0.0, 1.0);
    s.mono_below_hz = kBassMonoMinHz * std::pow(kBassMonoMaxHz / kBassMonoMinHz, f);
    s.slope_db = bass_mono_slope_db(slope_step);
    s.width_low_pct = std::clamp(low_pos, 0.0, 1.0) * 100.0;
    s.width_high_pct = std::clamp(high_pos, 0.0, 1.0) * kBassMonoMaxPct;
    return s;
}

double bass_mono_side_percent(const BassMonoSettings& s, double hz) {
    const double wl = s.width_low_pct / 100.0, wh = s.width_high_pct / 100.0;
    // The processor blends the crossover in over a 5 % width difference, so
    // leaving the equal-width path is continuous; the curve does the same.
    const double d = std::fabs(wl - wh);
    const double mix = d >= kBassMonoBlendSpan ? 1.0 : d / kBassMonoBlendSpan;
    if (mix == 0.0) return s.width_high_pct;
    const Pair p = branches(s.slope_db, hz / s.mono_below_hz);
    return std::abs((1.0 - mix) * wh + mix * (wl * p.low + wh * p.high)) * 100.0;
}

double bass_mono_transition_ratio(int slope_db) {
    switch (slope_db) {
        case 6: return 4.0;
        case 12: return 2.5;
        case 18: return 2.0;
        default: return 1.6;
    }
}

std::string bass_mono_hz_text(double hz) {
    char buf[32];
    if (hz >= 1000.0) std::snprintf(buf, sizeof buf, "%.1f kHz", hz / 1000.0);
    else if (hz >= 100.0) std::snprintf(buf, sizeof buf, "%.0f Hz", hz);
    else std::snprintf(buf, sizeof buf, "%.1f Hz", hz);
    return buf;
}

}  // namespace sonora::ui
