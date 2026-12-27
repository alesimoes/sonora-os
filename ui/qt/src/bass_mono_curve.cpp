// SPDX-License-Identifier: GPL-3.0-or-later
#include "bass_mono_curve.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>

namespace sonora::ui {
namespace {

using Cx = std::complex<double>;

// The pole of Clean on the dial, over the dial (bass_mono/include, side_crossover.h).
constexpr double kCleanDialRatio = 3.7697616;

struct Pair {
    Cx low, high;
};

// Low and high legs of the side crossover at s = j x, as the processor builds
// them (ADR-0382 section 2). Clean: amendment 3. 12: Linkwitz-Riley 2 with the high leg inverted,
// both legs through a first-order all-pass; 18: third-order Butterworth, no
// inversion; 24: Linkwitz-Riley 4. The widths sum them, so only their phase
// relation matters to the magnitude drawn.
Pair branches(int slope_db, double x) {
    const Cx s(0.0, x);
    const Cx one(1.0, 0.0);
    switch (slope_db) {
        case kBassMonoClean: {
            // Two one-poles, high = 1 - low: the legs sum to 1, no all-pass.
            const Cx low = one / ((one + s) * (one + s));
            return {low, one - low};
        }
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

int bass_mono_slope_db(int step) {
    const int k = std::clamp(step, 0, kBassMonoSlopes - 1);
    return k == kBassMonoSlopes - 1 ? kBassMonoClean : 6 * (k + 1);
}

BassMonoSettings bass_mono_from_positions(double freq_pos, int slope_step, double low_pos, double high_pos,
                                          bool clean_on_dial) {
    BassMonoSettings s;
    const double f = std::clamp(freq_pos, 0.0, 1.0);
    s.mono_below_hz = kBassMonoMinHz * std::pow(kBassMonoMaxHz / kBassMonoMinHz, f);
    s.slope_db = bass_mono_slope_db(slope_step);
    s.width_low_pct = std::clamp(low_pos, 0.0, 1.0) * 100.0;
    s.width_high_pct = std::clamp(high_pos, 0.0, 1.0) * kBassMonoMaxPct;
    s.clean_on_dial = clean_on_dial;
    return s;
}

namespace {

Cx side_gain(const BassMonoSettings& s, double hz) {
    const double wl = s.width_low_pct / 100.0, wh = s.width_high_pct / 100.0;
    const bool on_dial = s.slope_db == kBassMonoClean && s.clean_on_dial;
    const Pair p = branches(s.slope_db, hz / (s.mono_below_hz * (on_dial ? kCleanDialRatio : 1.0)));
    return wl * p.low + wh * p.high;
}

}  // namespace

double bass_mono_side_percent(const BassMonoSettings& s, double hz) { return std::abs(side_gain(s, hz)) * 100.0; }

double bass_mono_side_db(const BassMonoSettings& s, double hz) {
    return 20.0 * std::log10(std::max(std::abs(side_gain(s, hz)), 1e-6));
}

double bass_mono_side_degrees(const BassMonoSettings& s, double hz) {
    return std::arg(side_gain(s, hz)) * 180.0 / 3.14159265358979323846;
}

double bass_mono_fold_hz(const BassMonoSettings& s) {
    const double half = 0.5011872336272722 * s.width_high_pct;  // -6 dB
    if (!(half > 0.0)) return 0.0;
    // Down from the top, a 48th of an octave at a time, to the first crossing.
    constexpr double kStep = 1.0145453349375237;  // 2^(1/48)
    double above = 20000.0;
    for (double hz = above; hz >= 1.0; hz /= kStep) {
        if (bass_mono_side_percent(s, hz) > half) {
            above = hz;
            continue;
        }
        double below = hz;
        for (int i = 0; i < 30; ++i) {
            const double mid = std::sqrt(above * below);
            (bass_mono_side_percent(s, mid) > half ? above : below) = mid;
        }
        return std::sqrt(above * below);
    }
    return 0.0;
}

double bass_mono_transition_ratio(int slope_db) {
    switch (slope_db) {
        case 6:
        case kBassMonoClean: return 4.0;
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
