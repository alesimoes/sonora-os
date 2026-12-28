// SPDX-License-Identifier: GPL-3.0-or-later
// The oversize 4x12 and its matched speaker, forward 60: the parts' figures
// against the catalogue's, the curve against the stated range, and the closed
// box they make. The computed response (cab_response.cpp) is not covered here.
#include <cmath>
#include <cstdint>
#include <cstdio>

#include "../src/cab_model.h"

namespace {
int failures = 0;
#define CHECK(c)                                                             \
    do {                                                                     \
        if (!(c)) {                                                          \
            std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                      \
        }                                                                    \
    } while (0)

using sonora::native::cab::kMaxCurvePoints;
using sonora::native::cab::SpeakerModel;

std::uint32_t count(const SpeakerModel& s) {
    std::uint32_t n = 0;
    while (n < kMaxCurvePoints && s.on_axis[n].hz > 0.0) ++n;
    return n;
}

// Straight lines on a log frequency axis between the points.
double level(const SpeakerModel& s, double hz) {
    const std::uint32_t n = count(s);
    if (n == 0) return -200.0;
    if (hz <= s.on_axis[0].hz) return s.on_axis[0].db;
    for (std::uint32_t i = 1; i < n; ++i) {
        const auto &a = s.on_axis[i - 1], &b = s.on_axis[i];
        if (hz <= b.hz) return a.db + (b.db - a.db) * std::log(hz / a.hz) / std::log(b.hz / a.hz);
    }
    return s.on_axis[n - 1].db;
}
}  // namespace

int main() {
    using namespace sonora;
    const SpeakerModel s = native::cab::forward_60();
    const native::cab::BoxModel b = native::cab::oversize_4x12();
    const cabinets::CabinetInfo* c = cabinets::cabinet(9);
    CHECK(c != nullptr && c->matched == 3 && c->back == cabinets::Back::Closed && !c->slanted);
    if (c == nullptr) return 1;
    const cabinets::SpeakerInfo& info = cabinets::kSpeakers[2];

    CHECK(s.fs_hz.v == info.resonance_hz && s.fs_hz.origin == dsp::Origin::Sourced);
    CHECK(s.q_total.v > 0.0 && s.vas_litres.v > 0.0 && s.breakup_hz.v > 0.0);
    CHECK(s.cone_radius_m.v > 0.0 && s.cone_radius_m.v < info.inches * 0.0254 / 2.0);
    CHECK(s.cone_depth_m.v > 0.0 && s.cone_depth_m.v < b.depth_m.v);

    const std::uint32_t n = count(s);
    CHECK(n >= 2);
    for (std::uint32_t i = 1; i < n; ++i) CHECK(s.on_axis[i].hz > s.on_axis[i - 1].hz);

    // The -10 dB edges within a third of an octave of the stated 70 Hz - 5 kHz.
    const double third = std::pow(2.0, 1.0 / 3.0);
    double low = 0.0, high = 0.0;
    for (double hz = 20.0; hz < 20000.0; hz *= 1.005) {
        if (level(s, hz) < -10.0) continue;
        if (low == 0.0) low = hz;
        high = hz;
    }
    CHECK(low > info.low_hz / third && low < info.low_hz * third);
    CHECK(high > info.high_hz / third && high < info.high_hz * third);
    // Loud in the upper mids.
    CHECK(level(s, 2600.0) > level(s, 400.0) + 4.0);

    CHECK(std::abs(b.width_m.v - 0.835) < 1e-9 && std::abs(b.height_m.v - 0.765) < 1e-9);
    CHECK(std::abs(b.depth_m.v - 0.362) < 1e-9);
    CHECK(b.miked < c->speaker_count);
    CHECK(b.leak_q.v > 0.0 && b.slant_degrees.v == 0.0);
    // Four speakers' air fits inside the outside size.
    CHECK(b.litres_per_speaker.v * 4.0 < b.width_m.v * b.height_m.v * b.depth_m.v * 1000.0);
    if (b.litres_per_speaker.v > 0.0) {
        const double k = std::sqrt(1.0 + s.vas_litres.v / b.litres_per_speaker.v);
        const double fc = s.fs_hz.v * k, qtc = s.q_total.v * k;
        CHECK(fc > 95.0 && fc < 125.0);
        CHECK(qtc > 0.7 && qtc < 1.1);
    }
    return failures == 0 ? 0 : 1;
}
