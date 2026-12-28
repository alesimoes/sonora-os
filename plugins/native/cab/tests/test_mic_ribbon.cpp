// SPDX-License-Identifier: GPL-3.0-or-later
//
// The ribbon microphone's data (mics/ribbon.cpp) against what its sheet
// states. What the model makes of it (proximity, place, distance) is
// cab_model's own test.
#include <cmath>
#include <cstdio>

#include "../src/cab_model.h"

namespace {

using sonora::native::cab::kMaxCurvePoints;
using sonora::native::cab::MicModel;

int failures = 0;

void check(bool ok, const char* what, double at) {
    if (ok) return;
    std::printf("FAIL: %s (at %g)\n", what, at);
    ++failures;
}

std::uint32_t count(const MicModel& m) {
    std::uint32_t n = 0;
    while (n < kMaxCurvePoints && m.on_axis[n].hz > 0.0) ++n;
    return n;
}

// Straight lines on a log frequency axis, the ends held.
double level_at(const MicModel& m, double hz) {
    const std::uint32_t n = count(m);
    if (n == 0) return -1000.0;
    if (hz <= m.on_axis[0].hz) return m.on_axis[0].db;
    for (std::uint32_t i = 1; i < n; ++i) {
        const auto &a = m.on_axis[i - 1], &b = m.on_axis[i];
        if (hz <= b.hz) return a.db + (b.db - a.db) * std::log(hz / a.hz) / std::log(b.hz / a.hz);
    }
    return m.on_axis[n - 1].db;
}

}  // namespace

int main() {
    const MicModel m = sonora::native::cab::ribbon_mic();
    const auto& info = sonora::cabinets::kMics[1];
    check(info.kind == sonora::cabinets::MicKind::Ribbon, "catalogue row is the ribbon", 1);

    check(m.gradient.v == 1.0, "figure of eight", m.gradient.v);
    check(m.curve_metres.v > 1.0 && m.curve_metres.v < 2.0, "curve distance", m.curve_metres.v);

    const std::uint32_t n = count(m);
    check(n >= 2, "a curve", n);
    for (std::uint32_t i = 1; i < n; ++i) check(m.on_axis[i].hz > m.on_axis[i - 1].hz, "ascending", m.on_axis[i].hz);

    // The stated range and tolerance.
    for (double hz = info.low_hz; hz <= info.high_hz; hz *= 1.05)
        check(std::fabs(level_at(m, hz)) <= 3.0, "within 3 dB", hz);

    // The line's shape: the bass bump, the low-mid dip, the upper-mid lift,
    // the fall at the top.
    check(level_at(m, 36.0) > 1.0, "bass bump", 36.0);
    check(level_at(m, 600.0) < -2.0, "low-mid dip", 600.0);
    check(level_at(m, 3800.0) > 1.0, "upper-mid lift", 3800.0);
    check(level_at(m, 16500.0) < -2.5, "top fall", 16500.0);
    check(level_at(m, 21.0) < -4.0, "infrasonic fall", 21.0);

    if (failures == 0) std::printf("ribbon microphone: ok\n");
    return failures == 0 ? 0 : 1;
}
