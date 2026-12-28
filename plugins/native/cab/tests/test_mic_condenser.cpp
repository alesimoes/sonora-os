// SPDX-License-Identifier: GPL-3.0-or-later
// The condenser's figures: the published curve's features, its stated range,
// its pattern and the proximity effect they give.
#include <cmath>
#include <cstdint>
#include <cstdio>

#include "../src/cab_model.h"

namespace {

using sonora::native::cab::MicModel;

int failures = 0;
#define CHECK(c)                                                             \
    do {                                                                     \
        if (!(c)) {                                                          \
            std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                      \
        }                                                                    \
    } while (0)

constexpr double kPi = 3.14159265358979323846;

std::uint32_t count(const MicModel& m) {
    std::uint32_t n = 0;
    while (n < sonora::native::cab::kMaxCurvePoints && m.on_axis[n].hz > 0.0) ++n;
    return n;
}

// Straight lines in (log f, dB) between the points.
double at(const MicModel& m, double hz) {
    const std::uint32_t n = count(m);
    if (n == 0) return std::nan("");
    if (hz <= m.on_axis[0].hz) return m.on_axis[0].db;
    for (std::uint32_t i = 1; i < n; ++i) {
        const auto &a = m.on_axis[i - 1], &b = m.on_axis[i];
        if (hz <= b.hz) return a.db + (b.db - a.db) * std::log(hz / a.hz) / std::log(b.hz / a.hz);
    }
    return m.on_axis[n - 1].db;
}

// |1 + g / (jkr)| in dB, against the curve's own distance.
double proximity_db(const MicModel& m, double hz, double metres) {
    const auto gain = [&](double r) { return std::hypot(1.0, m.gradient.v * 343.0 / (2.0 * kPi * hz * r)); };
    return 20.0 * std::log10(gain(metres) / gain(m.curve_metres.v));
}

void test_points(const MicModel& m) {
    const std::uint32_t n = count(m);
    CHECK(n >= 8);
    for (std::uint32_t i = 1; i < n; ++i) CHECK(m.on_axis[i].hz > m.on_axis[i - 1].hz);
    CHECK(n > 0 && m.on_axis[0].hz <= 20.0);
    CHECK(n > 0 && m.on_axis[n - 1].hz >= 20000.0);
}

void test_curve(const MicModel& m) {
    for (double hz = 80.0; hz <= 5000.0; hz *= 1.05) CHECK(std::fabs(at(m, hz)) <= 0.5);
    CHECK(at(m, 40.0) < -2.0 && at(m, 40.0) > -4.0);    // the compensated bass
    CHECK(at(m, 20.0) < -6.0 && at(m, 20.0) > -10.0);
    CHECK(at(m, 9000.0) > 1.8 && at(m, 9000.0) < 3.0);  // the top rise
    CHECK(at(m, 20000.0) < -8.0 && at(m, 20000.0) > -11.0);
    for (double hz = 20.0; hz <= 20000.0; hz *= 1.02) CHECK(at(m, hz) <= 3.0);
}

void test_pattern_and_proximity(const MicModel& m) {
    const auto polar = [&](double angle) { return std::fabs(1.0 - m.gradient.v + m.gradient.v * std::cos(angle)); };
    CHECK(std::fabs(polar(kPi / 2.0) - 0.5) < 1e-9);  // -6 dB at the side
    CHECK(polar(kPi) < 1e-9);                         // rear null
    CHECK(m.curve_metres.v == 1.0);
    // The maker's claim: uniform at 30 to 40 cm.
    for (double hz = 50.0; hz <= 1000.0; hz *= 1.05)
        CHECK(std::fabs(at(m, hz) + proximity_db(m, hz, 0.35)) <= 3.0);
    // 2.5 cm from the cloth, plus the cloth to the cone.
    const double close = (sonora::cabinets::kDefaultDistanceCm + sonora::cabinets::kGrilleCm) / 100.0;
    const double boost = proximity_db(m, 100.0, close);
    CHECK(boost > 13.0 && boost < 18.0);
    CHECK(proximity_db(m, 5000.0, close) < 0.2);
}

}  // namespace

int main() {
    const MicModel m = sonora::native::cab::condenser_mic();
    test_points(m);
    test_curve(m);
    test_pattern_and_proximity(m);
    return failures == 0 ? 0 : 1;
}
