// SPDX-License-Identifier: GPL-3.0-or-later
//
// The large dynamic's figures (ADR-0417 section 5): the published curve's
// shape, the cardioid, and the proximity effect those figures lead to. The
// whole cabinet's response is cab_model.cpp's to test.
#include <cmath>
#include <complex>
#include <cstdio>

#include "../src/cab_model.h"

namespace {

using sonora::native::cab::kMaxCurvePoints;
using sonora::native::cab::MicModel;

int failures = 0;

void check(bool ok, const char* what, double got) {
    if (ok) return;
    std::printf("FAIL: %s (got %.3f)\n", what, got);
    ++failures;
}

std::uint32_t count(const MicModel& m) {
    std::uint32_t n = 0;
    while (n < kMaxCurvePoints && m.on_axis[n].hz > 0.0) ++n;
    return n;
}

// Straight lines on a log frequency axis, as the plot the points came from.
double at(const MicModel& m, double hz) {
    const std::uint32_t n = count(m);
    if (n == 0) return std::nan("");
    if (hz <= m.on_axis[0].hz) return m.on_axis[0].db;
    for (std::uint32_t i = 1; i < n; ++i) {
        const auto& a = m.on_axis[i - 1];
        const auto& b = m.on_axis[i];
        if (hz <= b.hz) return a.db + (b.db - a.db) * std::log(hz / a.hz) / std::log(b.hz / a.hz);
    }
    return m.on_axis[n - 1].db;
}

double pattern_db(const MicModel& m, double degrees) {
    const double g = m.gradient.v;
    return 20.0 * std::log10(std::abs(1.0 - g + g * std::cos(degrees * 3.14159265358979323846 / 180.0)) + 1e-12);
}

// The gradient share's near-field rise at `metres`, against the curve's own distance.
double proximity_db(const MicModel& m, double hz, double metres) {
    const auto gain = [&](double r) {
        const double kr = 2.0 * 3.14159265358979323846 * hz / 343.0 * r;
        return std::abs(std::complex<double>(1.0, -m.gradient.v / kr));
    };
    return 20.0 * std::log10(gain(metres) / gain(m.curve_metres.v));
}

}  // namespace

int main() {
    const MicModel m = sonora::native::cab::large_dynamic_mic();
    const std::uint32_t n = count(m);
    check(n >= 8, "the curve has points", n);
    for (std::uint32_t i = 1; i < n; ++i)
        check(m.on_axis[i].hz > m.on_axis[i - 1].hz, "frequencies ascend", m.on_axis[i].hz);

    check(std::abs(at(m, 1000.0)) < 0.01, "0 dB at 1 kHz", at(m, 1000.0));
    for (double hz : {100.0, 200.0, 500.0}) check(std::abs(at(m, hz)) < 0.5, "flat lows and mids", at(m, hz));
    check(std::abs(at(m, 40.0) + 7.8) < 0.5, "low roll-off at 40 Hz", at(m, 40.0));
    check(std::abs(at(m, 63.0) + 2.5) < 0.5, "low roll-off at 63 Hz", at(m, 63.0));
    check(std::abs(at(m, 4700.0) - 7.9) < 0.5, "presence peak", at(m, 4700.0));
    for (double hz = 40.0; hz < 20000.0; hz *= 1.05) check(at(m, hz) <= 8.4, "nothing above the peak", at(m, hz));
    check(std::abs(at(m, 10000.0) - 5.0) < 0.6, "shelf at 10 kHz", at(m, 10000.0));
    check(std::abs(at(m, 17000.0) + 1.8) < 1.5, "top roll-off at 17 kHz", at(m, 17000.0));
    check(at(m, 20000.0) < -8.0, "gone by 20 kHz", at(m, 20000.0));

    check(std::abs(pattern_db(m, 90.0) + 6.02) < 0.1, "cardioid at 90 degrees", pattern_db(m, 90.0));
    check(pattern_db(m, 180.0) < -20.0, "cardioid rear null", pattern_db(m, 180.0));

    check(std::abs(proximity_db(m, 100.0, m.curve_metres.v)) < 1e-9, "none at the curve's distance", 0.0);
    double last = 100.0;
    for (double cm : {2.0, 4.5, 10.0, 32.0}) {
        const double boost = proximity_db(m, 100.0, cm / 100.0);
        check(boost > 0.0 && boost < last, "lows fall with distance", boost);
        last = boost;
    }
    check(std::abs(proximity_db(m, 100.0, 0.045) - 15.5) < 0.5, "close-miked lows at 100 Hz",
          proximity_db(m, 100.0, 0.045));
    check(proximity_db(m, 5000.0, 0.045) < 0.2, "no proximity at 5 kHz", proximity_db(m, 5000.0, 0.045));

    if (failures == 0) std::printf("large dynamic: ok\n");
    return failures == 0 ? 0 : 1;
}
