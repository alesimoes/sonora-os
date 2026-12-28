// SPDX-License-Identifier: GPL-3.0-or-later
//
// The dynamic microphone's table (src/mics/dynamic.cpp) against what its data
// sheet's graph shows. The expected figures are read at frequencies of their
// own, not copied from the table. The points are read as straight lines in dB
// over log frequency.
#include <cmath>
#include <cstdio>

#include "../src/cab_model.h"

namespace {

using sonora::native::cab::kMaxCurvePoints;
using sonora::native::cab::MicModel;

int failures = 0;

void check(bool ok, const char* what, double got) {
    if (ok) return;
    std::printf("FAIL %s: %g\n", what, got);
    ++failures;
}

std::uint32_t count(const MicModel& m) {
    std::uint32_t n = 0;
    while (n < kMaxCurvePoints && m.on_axis[n].hz > 0.0) ++n;
    return n;
}

double at(const MicModel& m, double hz) {
    const std::uint32_t n = count(m);
    for (std::uint32_t i = 1; i < n; ++i) {
        const auto& a = m.on_axis[i - 1];
        const auto& b = m.on_axis[i];
        if (hz <= b.hz) return a.db + (b.db - a.db) * std::log(hz / a.hz) / std::log(b.hz / a.hz);
    }
    return std::nan("");
}

void near(const MicModel& m, double hz, double db, double tolerance) {
    const double got = at(m, hz) - at(m, 1000.0);
    char what[48];
    std::snprintf(what, sizeof what, "%g Hz relative to 1 kHz", hz);
    check(std::fabs(got - db) <= tolerance, what, got);
}

}  // namespace

int main() {
    const MicModel m = sonora::native::cab::dynamic_mic();
    const std::uint32_t n = count(m);
    check(n >= 2, "points", n);
    if (n < 2) return 1;
    for (std::uint32_t i = 1; i < n; ++i) check(m.on_axis[i].hz > m.on_axis[i - 1].hz, "ascending", m.on_axis[i].hz);
    check(m.on_axis[0].hz <= 40.0, "reaches the stated low end", m.on_axis[0].hz);
    check(m.on_axis[n - 1].hz >= 15000.0, "reaches the stated high end", m.on_axis[n - 1].hz);

    near(m, 50.0, -10.0, 1.0);
    near(m, 100.0, -4.5, 1.0);
    near(m, 200.0, -0.5, 1.0);
    near(m, 500.0, -1.2, 1.0);
    near(m, 3000.0, 2.0, 1.0);
    near(m, 6000.0, 6.2, 1.0);
    near(m, 8000.0, 2.2, 1.0);
    near(m, 9500.0, 3.8, 1.0);
    near(m, 14000.0, -2.0, 2.0);

    // Cardioid: (1 - g) + g cos(angle) has its null at the back.
    check(m.gradient.v == 0.5, "cardioid gradient", m.gradient.v);
    check(m.gradient.origin == sonora::dsp::Origin::Sourced, "pattern is the sheet's", m.gradient.v);
    // The sheet states no distance, so the table must not claim one.
    check(m.curve_metres.v > 0.3, "curve taken far from proximity", m.curve_metres.v);
    check(m.curve_metres.origin == sonora::dsp::Origin::Assumed, "distance is ours", m.curve_metres.v);

    return failures == 0 ? 0 : 1;
}
