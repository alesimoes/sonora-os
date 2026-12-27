// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Bass Mono's curve window: the response against the formulas of the
// plan (section 5) at FREQ/4, FREQ and 4 FREQ for every slope, the flat case,
// and the mapping from the parameters' positions. No Qt.
#include <cmath>
#include <complex>
#include <cstdio>

#include "bass_mono_curve.h"

using namespace sonora::ui;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)
static bool near(double a, double b, double e = 1e-6) { return std::fabs(a - b) <= e; }

// Hand-evaluated |G| at x = 1 (the crossover): the pair's magnitudes there.
static void at_the_crossover() {
    // 6: LP = 1/(1+j), HP = j/(1+j); wL = 0, wH = 1 -> |HP| = 1/sqrt2
    BassMonoSettings s{100.0, 6, 0.0, 100.0};
    CHECK(near(bass_mono_side_percent(s, 100.0), 100.0 / std::sqrt(2.0)));
    // 12 (LR2): -6 dB at the crossover for each branch: |HP| = 1/2
    s.slope_db = 12;
    CHECK(near(bass_mono_side_percent(s, 100.0), 50.0));
    // 24 (LR4): 1/2 as well
    s.slope_db = 24;
    CHECK(near(bass_mono_side_percent(s, 100.0), 50.0));
    // 18 (Butterworth 3): -3 dB
    s.slope_db = 18;
    CHECK(near(bass_mono_side_percent(s, 100.0), 100.0 / std::sqrt(2.0)));
}

static void away_from_the_crossover() {
    for (int slope : {6, 12, 18, 24}) {
        const BassMonoSettings s{90.0, slope, 0.0, 100.0};
        // Six octaves of room: the high branch is unity, the low one nothing.
        CHECK(bass_mono_side_percent(s, 90.0 * 64.0) > 99.0);
        CHECK(bass_mono_side_percent(s, 90.0 / 64.0) < 2.0);  // 6 dB/oct: x/sqrt(1+x^2) is 1.6 %
    }
    // Closed forms at x = 4 and x = 1/4 for the first-order and LR2 branches.
    const BassMonoSettings a{100.0, 6, 0.0, 100.0};
    CHECK(near(bass_mono_side_percent(a, 400.0), 100.0 * 4.0 / std::sqrt(17.0)));
    CHECK(near(bass_mono_side_percent(a, 25.0), 100.0 * 0.25 / std::sqrt(1.0 + 0.0625)));
    const BassMonoSettings b{100.0, 12, 0.0, 100.0};
    CHECK(near(bass_mono_side_percent(b, 400.0), 100.0 * 16.0 / 17.0));
    CHECK(near(bass_mono_side_percent(b, 25.0), 100.0 * 0.0625 / 1.0625));
}

static void both_widths_mix() {
    // wL = 100, wH = 0 mirrors it: LP at the crossover for LR2 is 1/2 too.
    const BassMonoSettings s{100.0, 12, 100.0, 0.0};
    CHECK(near(bass_mono_side_percent(s, 100.0), 50.0));
    CHECK(bass_mono_side_percent(s, 10.0) > 95.0);
    // Equal widths: a flat line (the sum of the legs is an all-pass).
    const BassMonoSettings flat{100.0, 12, 60.0, 60.0};
    for (double hz : {20.0, 100.0, 5000.0}) CHECK(near(bass_mono_side_percent(flat, hz), 60.0));
    // Close widths: no blend and no notch (ADR-0382 amendment). 24 dB/oct at
    // the corner: LP = HP = -1/2, so |G| = (wL + wH)/2, between the widths.
    const BassMonoSettings near_eq{100.0, 24, 97.5, 100.0};
    CHECK(near(bass_mono_side_percent(near_eq, 100.0), 98.75, 1e-9));
    for (int slope : {6, 12, 18, 24}) {
        for (double wl = 90.0; wl <= 100.0; wl += 0.5) {
            for (double x = 0.1; x < 10.0; x *= 1.1) {
                const double g = bass_mono_side_percent({100.0, slope, wl, 100.0}, 100.0 * x);
                CHECK(g >= wl * 0.994 && g <= 100.0 * 1.006);
            }
        }
    }
    CHECK(near(bass_mono_side_percent({100.0, 24, 95.0, 100.0}, 100.0), 97.5, 1e-9));
    CHECK(near(bass_mono_side_percent({100.0, 24, 95.0, 100.0}, 100.0), 97.5, 1e-9));
    CHECK(near(bass_mono_side_percent({100.0, 24, 90.0, 100.0}, 100.0), 95.0, 1e-9));
    // A boost above is drawn above 100 %.
    const BassMonoSettings wide{100.0, 24, 0.0, 200.0};
    CHECK(bass_mono_side_percent(wide, 10000.0) > 190.0);
}

// The sums have closed forms (the branches share a phase), which also show
// the response runs monotonically between the two widths with no bump.
static void closed_forms() {
    for (double x : {0.1, 0.4, 1.0, 2.5, 9.0}) {
        const double wl = 80.0, wh = 30.0, hz = 100.0 * x;
        const BassMonoSettings s12{100.0, 12, wl, wh};
        CHECK(near(bass_mono_side_percent(s12, hz), (wl + wh * x * x) / (1.0 + x * x), 1e-9));
        const BassMonoSettings s18{100.0, 18, wl, wh};
        const double x6 = std::pow(x, 6.0);
        CHECK(near(bass_mono_side_percent(s18, hz), std::sqrt((wl * wl + wh * wh * x6) / (1.0 + x6)), 1e-9));
        const BassMonoSettings s24{100.0, 24, wl, wh};
        const double x4 = std::pow(x, 4.0);
        CHECK(near(bass_mono_side_percent(s24, hz), (wl + wh * x4) / (1.0 + x4), 1e-9));
    }
    for (int slope : {12, 18, 24}) {
        double last = 80.0;
        for (double x = 0.05; x < 20.0; x *= 1.05) {
            const double g = bass_mono_side_percent({100.0, slope, 80.0, 30.0}, 100.0 * x);
            CHECK(g <= last + 1e-9 && g >= 30.0 - 1e-9);
            last = g;
        }
    }
}

// Clean (ADR-0382 amendment 3): |wH + (wL - wH) / (1 + jx)^2| at ten points,
// and between the widths within the 1.25 dB peak the amendment states.
static void clean_law() {
    using Cx = std::complex<double>;
    const BassMonoSettings s{100.0, kBassMonoClean, 15.0, 100.0};
    for (double x : {0.05, 0.1, 0.25, 0.5, 0.8, 1.0, 1.4, 2.0, 4.0, 10.0}) {
        const Cx one(1.0, 0.0), d = one + Cx(0.0, x);
        const double want = std::abs(1.0 + (0.15 - 1.0) / (d * d)) * 100.0;
        CHECK(near(bass_mono_side_percent(s, 100.0 * x), want, 1e-9));
        const double g = bass_mono_side_percent(s, 100.0 * x);
        CHECK(g >= 15.0 - 1e-9 && g <= 100.0 * std::pow(10.0, 1.25 / 20.0) + 1e-9);
    }
    // wL = 0 at the corner: |1 - 1/(1+j)^2| = |1 + 0.5j|.
    CHECK(near(bass_mono_side_percent({100.0, kBassMonoClean, 0.0, 100.0}, 100.0), 100.0 * std::sqrt(1.25), 1e-9));
}

// Clean on the dial (ADR-0388): the numbers plugins/native/bass_mono/tests/test_bass_mono_v2.cpp
// holds the processor to, so the window and the sound cannot part.
static void clean_on_the_dial() {
    const struct { double wl, wh, ratio, percent, degrees; } table[] = {
        {0.0, 100.0, 0.25, 13.2126, 84.3109}, {0.0, 100.0, 1.0, 50.0, 67.8421},  {0.0, 100.0, 2.0, 85.6651, 48.9614},
        {0.0, 100.0, 8.0, 112.4436, 7.1588},  {25.0, 150.0, 0.5, 44.854, 45.5545}, {25.0, 150.0, 3.8, 162.7657, 22.3899}};
    for (const auto& t : table) {
        const BassMonoSettings s{90.0, kBassMonoClean, t.wl, t.wh, true};
        CHECK(near(bass_mono_side_percent(s, 90.0 * t.ratio), t.percent, 1e-3));
        CHECK(near(bass_mono_side_degrees(s, 90.0 * t.ratio), t.degrees, 1e-3));
    }
    CHECK(near(bass_mono_side_db({90.0, kBassMonoClean, 0.0, 100.0, true}, 90.0), -6.0206, 1e-3));
}

static void fold_point() {
    CHECK(near(bass_mono_fold_hz({90.0, kBassMonoClean, 0.0, 100.0, true}), 90.0, 0.5));
    CHECK(near(bass_mono_fold_hz({90.0, kBassMonoClean, 0.0, 100.0, false}), 90.0 / 3.7698, 0.2));
    CHECK(near(bass_mono_fold_hz({90.0, 24, 0.0, 100.0}), 90.0, 0.5));
    // The low width over half the high one: never 6 dB down. Nor when the lows are the wider.
    CHECK(bass_mono_fold_hz({90.0, 24, 60.0, 100.0}) == 0.0 && bass_mono_fold_hz({90.0, 24, 100.0, 0.0}) == 0.0);
    // 12 dB/oct turns the sides over around the dial; Clean never passes a quarter turn.
    CHECK(std::fabs(bass_mono_side_degrees({90.0, 12, 0.0, 100.0}, 90.0)) > 90.0);
    for (double hz = 5.0; hz < 5000.0; hz *= 1.1)
        CHECK(std::fabs(bass_mono_side_degrees({90.0, kBassMonoClean, 0.0, 100.0, true}, hz)) < 90.0);
}

static void positions() {
    BassMonoSettings s = bass_mono_from_positions(0.0, 0, 0.0, 0.0);
    CHECK(near(s.mono_below_hz, 20.0) && s.slope_db == 6 && near(s.width_low_pct, 0.0) && near(s.width_high_pct, 0.0));
    s = bass_mono_from_positions(1.0, 3, 1.0, 1.0);
    CHECK(near(s.mono_below_hz, 500.0) && s.slope_db == 24 && near(s.width_low_pct, 100.0) && near(s.width_high_pct, 200.0));
    // The descriptor's default 90 Hz sits at ln(4.5)/ln(25) of the knob.
    s = bass_mono_from_positions(std::log(4.5) / std::log(25.0), 1, 0.0, 0.5);
    CHECK(near(s.mono_below_hz, 90.0, 1e-9) && s.slope_db == 12 && near(s.width_high_pct, 100.0));
    CHECK(bass_mono_slope_db(-3) == 6 && bass_mono_slope_db(9) == kBassMonoClean && bass_mono_slope_db(3) == 24);
    // Out-of-range positions clamp, never extrapolate.
    s = bass_mono_from_positions(2.0, 1, -1.0, 3.0);
    CHECK(near(s.mono_below_hz, 500.0) && near(s.width_low_pct, 0.0) && near(s.width_high_pct, 200.0));
}

static void words() {
    CHECK(bass_mono_transition_ratio(6) == 4.0 && bass_mono_transition_ratio(12) == 2.5);
    CHECK(bass_mono_transition_ratio(18) == 2.0 && bass_mono_transition_ratio(24) == 1.6);
    CHECK(bass_mono_transition_ratio(kBassMonoClean) == 4.0);
    CHECK(bass_mono_hz_text(90.0) == "90.0 Hz");
    CHECK(bass_mono_hz_text(120.0) == "120 Hz");
    CHECK(bass_mono_hz_text(1200.0) == "1.2 kHz");
}

int main() {
    at_the_crossover();
    away_from_the_crossover();
    both_widths_mix();
    closed_forms();
    clean_law();
    clean_on_the_dial();
    fold_point();
    positions();
    words();
    return failures == 0 ? 0 : 1;
}
