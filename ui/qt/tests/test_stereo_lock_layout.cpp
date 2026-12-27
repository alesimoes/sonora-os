// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Stereo Lock's faceplate numbers (stereo_lock_layout.h): the telemetry
// order and parameter ids the panel assumes, the ribbon's mapping, the
// marker limits, the meter fractions, texts and smoothing. No Qt.
#include <cmath>
#include <cstdio>
#include <limits>
#include <set>

#include "stereo_lock_layout.h"

using namespace sonora::ui;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)
static bool near(double a, double b, double e = 1e-6) { return std::fabs(a - b) <= e; }
static const double kNaN = std::numeric_limits<double>::quiet_NaN();

static void telemetry_and_keys() {
    // Four curves, one a unit, named as the descriptor's; six points a series.
    CHECK(std::string(stereo_lock_curve_id(kStereoLockBalance)) == "balance");
    CHECK(std::string(stereo_lock_curve_id(kStereoLockCorrelation)) == "correlation");
    CHECK(std::string(stereo_lock_curve_id(kStereoLockWidth)) == "width");
    CHECK(std::string(stereo_lock_curve_id(kStereoLockReduction)) == "reduction");
    CHECK(stereo_lock_point(kStereoLockOut, 2) == 8 && stereo_lock_series(kStereoLockWidth) == 3 &&
          stereo_lock_series(kStereoLockReduction) == 2);
    // 9 + 5 + 96 = 110 controls (bypass is the panel's own switch), all different.
    const auto& keys = stereo_lock_keys();
    CHECK(keys.size() == 110);
    CHECK(std::set<std::string>(keys.begin(), keys.end()).size() == 110);
    CHECK(stereo_lock_band_key(3, "target") == "b4_target");
    CHECK(stereo_lock_xover_key(0) == "x1" && stereo_lock_xover_key(4) == "x5");
}

// "Convert to the new law": the same times and the same bound, on the new ranges.
static void conversion() {
    const auto log_value = [](double lo, double hi, double pos) { return lo * std::pow(hi / lo, pos); };
    const double attack = std::log(80.0 / 5.0) / std::log(100.0), release = std::log(800.0 / 50.0) / std::log(100.0);
    CHECK(near(log_value(10.0, 5000.0, stereo_lock_converted_attack(attack)), 80.0, 1e-6));
    CHECK(near(log_value(50.0, 10000.0, stereo_lock_converted_release(release)), 800.0, 1e-6));
    CHECK(stereo_lock_converted_attack(0.0) == 0.0);  // 5 ms is under the new range: its least, 10 ms
    CHECK(near(18.0 * stereo_lock_converted_range(0.6), -20.0 * std::log10(0.4), 1e-9));
    CHECK(stereo_lock_converted_range(0.0) == 0.0 && stereo_lock_converted_range(1.0) == 1.0);
}

static void ribbon_mapping() {
    CHECK(near(stereo_lock_hz_of_position(0.0), 40.0) && near(stereo_lock_hz_of_position(1.0), 18000.0, 1e-6));
    CHECK(near(stereo_lock_position_of_hz(150.0), std::log(150.0 / 40.0) / std::log(450.0)));
    for (double hz : {40.0, 150.0, 2000.0, 18000.0}) CHECK(near(stereo_lock_hz_of_position(stereo_lock_position_of_hz(hz)), hz, 1e-6 * hz));
    CHECK(near(stereo_lock_position_of_hz(10.0), 0.0) && near(stereo_lock_position_of_hz(1e6), 1.0));
}

static void marker_limits() {
    const double sixth = std::pow(2.0, 1.0 / 6.0);
    // Free between neighbours, quantised to 1 Hz.
    CHECK(near(stereo_lock_marker_hz(212.4, 150.0 / 2, 400.0), 212.0));
    // Stops 1/6 octave short of each neighbour; never past the parameter's range.
    CHECK(near(stereo_lock_marker_hz(900.0, 150.0, 400.0), std::round(400.0 / sixth)));
    CHECK(near(stereo_lock_marker_hz(100.0, 150.0, 400.0), std::round(150.0 * sixth)));
    CHECK(near(stereo_lock_marker_hz(10.0, 0.0, 400.0), 40.0));
    CHECK(near(stereo_lock_marker_hz(1e6, 8000.0, 0.0), 18000.0));
    // Two neighbours closer than 1/3 octave: the marker sits between them, not on one.
    const double crowded = stereo_lock_marker_hz(500.0, 1000.0, 1100.0);
    CHECK(crowded > 1000.0 && crowded < 1100.0);
}

static void texts() {
    CHECK(stereo_lock_hz_text(150.0) == "150 Hz" && stereo_lock_hz_text(2000.0) == "2.00 kHz");
    CHECK(stereo_lock_range_text(150.0, 400.0) == "150-400 Hz");
    CHECK(stereo_lock_range_text(2000.0, 8000.0) == "2-8 kHz");
    CHECK(stereo_lock_range_text(400.0, 2000.0) == "400 Hz-2 kHz");
    CHECK(stereo_lock_range_text(12000.0, 20000.0) == "12-20 kHz");
    CHECK(stereo_lock_balance_text(1.24, 0.3, true) == "in +1.2  out +0.3");
    CHECK(stereo_lock_balance_text(-0.01, 0.0, true) == "in +0.0  out +0.0");  // no "-0.0"
    CHECK(stereo_lock_balance_text(1.24, 0.3, false) == "in +1.2");
    CHECK(stereo_lock_corr_text(0.36, 0.5, true) == "in 0.36  out 0.50");
    // No input reading: "--", whatever the out says; a missing out is just left off.
    CHECK(stereo_lock_balance_text(kNaN, 0.3, true) == "--" && stereo_lock_corr_text(kNaN, kNaN, true) == "--");
    CHECK(stereo_lock_corr_text(0.36, kNaN, true) == "in 0.36");
    CHECK(stereo_lock_width_text(-12.0, -15.06, true) == "in -12.0  out -15.1");
    CHECK(stereo_lock_reduction_text(3.24, 0.0) == "M -3.2  S -0.0" && stereo_lock_reduction_text(kNaN, 1.0) == "--");
}

static void fractions() {
    CHECK(near(stereo_lock_balance_fraction(3.0), 0.5) && near(stereo_lock_balance_fraction(-6.0), -1.0));
    CHECK(near(stereo_lock_balance_fraction(40.0), 1.0) && near(stereo_lock_balance_fraction(-40.0), -1.0));
    CHECK(near(stereo_lock_corr_fraction(0.25), 0.25) && near(stereo_lock_corr_fraction(7.0), 1.0));
    CHECK(near(stereo_lock_width_fraction(-30.0), 0.0) && near(stereo_lock_width_fraction(-12.0), 0.5) &&
          near(stereo_lock_width_fraction(60.0), 1.0) && std::isnan(stereo_lock_width_fraction(-1000.0)));
    CHECK(near(stereo_lock_reduction_fraction(6.0), 0.5) && near(stereo_lock_reduction_fraction(24.0), 1.0));
    CHECK(std::isnan(stereo_lock_balance_fraction(kNaN)) && std::isnan(stereo_lock_corr_fraction(kNaN)));
    CHECK(!stereo_lock_has_reading(kNaN) && !stereo_lock_has_reading(std::numeric_limits<double>::infinity()) &&
          stereo_lock_has_reading(0.0));
    // The processor's no-reading sentinel (stereo_lock.h kNoReading) is no reading.
    CHECK(!stereo_lock_has_reading(kStereoLockNoReading) && stereo_lock_balance_text(-1000.0, 0.3, true) == "--" &&
          std::isnan(stereo_lock_corr_fraction(-1000.0)) && std::isnan(stereo_lock_smooth(0.2, -1000.0, 33.0)));
}

static void smoothing() {
    // One pole, 100 ms: a step is 63.2 % of the way after one time constant, and never overshoots.
    CHECK(near(stereo_lock_smooth(0.0, 6.0, 100.0), 6.0 * (1.0 - std::exp(-1.0)), 1e-9));
    CHECK(near(stereo_lock_smooth(0.0, 6.0, 0.0), 0.0));
    double v = 0.0;
    for (int i = 0; i < 400; ++i) v = stereo_lock_smooth(v, 6.0, 33.0);
    CHECK(v <= 6.0 && near(v, 6.0, 1e-6));
    // A missing reading hides at once; the first one after it appears where it is.
    CHECK(std::isnan(stereo_lock_smooth(3.0, kNaN, 33.0)));
    CHECK(near(stereo_lock_smooth(kNaN, -2.5, 33.0), -2.5));
}

int main() {
    telemetry_and_keys();
    conversion();
    ribbon_mapping();
    marker_limits();
    texts();
    fractions();
    smoothing();
    if (failures == 0) std::printf("stereo_lock_layout: ok\n");
    return failures == 0 ? 0 : 1;
}
