// SPDX-License-Identifier: GPL-3.0-or-later
//
// The 4x12 slant and Broad 75 against what is published of their class: the
// parts' figures, the curve read from the sheet (80 Hz - 5 kHz, 97 dB, Fs
// 85 Hz), and the miked response computed from them. The response is a near
// field one, so it is held to the sheet's shape loosely, not point by point.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "../src/cab_model.h"

namespace {

using namespace sonora::native::cab;
namespace cabinets = sonora::cabinets;

int failures = 0;
#define CHECK(c)                                                        \
    do {                                                                \
        if (!(c)) {                                                     \
            std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                 \
        }                                                               \
    } while (0)

std::uint32_t count(const SpeakerModel& m) {
    std::uint32_t n = 0;
    while (n < kMaxCurvePoints && m.on_axis[n].hz > 0.0) ++n;
    return n;
}

// The curve at f, straight between points on a logarithmic frequency axis.
double curve_db(const SpeakerModel& m, double f) {
    const std::uint32_t n = count(m);
    for (std::uint32_t i = 1; i < n; ++i) {
        const CurvePoint a = m.on_axis[i - 1], b = m.on_axis[i];
        if (f <= b.hz) return a.db + (b.db - a.db) * std::log(f / a.hz) / std::log(b.hz / a.hz);
    }
    return n != 0 ? m.on_axis[n - 1].db : 0.0;
}

void parts() {
    const SpeakerModel m = broad_75();
    const cabinets::SpeakerInfo& info = cabinets::kSpeakers[0];
    CHECK(m.fs_hz.v == info.resonance_hz);
    CHECK(count(m) >= 2);
    for (std::uint32_t i = 1; i < count(m); ++i) CHECK(m.on_axis[i].hz > m.on_axis[i - 1].hz);
    CHECK(m.q_total.v > 0.0 && m.vas_litres.v > 0.0);
    CHECK(2.0 * m.cone_radius_m.v < info.inches * 0.0254);

    // dB is relative to the stated sensitivity: the mid band sits on it.
    double mid = 0.0;
    for (double f : {100.0, 200.0, 400.0, 800.0}) mid += curve_db(m, f) / 4.0;
    CHECK(std::fabs(mid) < 2.0);
    // The stated range: within 10 dB at its ends, gone an octave above.
    CHECK(curve_db(m, info.low_hz) > mid - 10.0);
    CHECK(curve_db(m, info.high_hz) > mid - 10.0);
    CHECK(curve_db(m, 2.0 * info.high_hz) < mid - 15.0);
    // The presence peak of the sheet, near 2.4 kHz.
    CHECK(curve_db(m, 2350.0) > mid + 7.0);

    const BoxModel b = slant_4x12();
    const cabinets::CabinetInfo& c = *cabinets::cabinet(7);
    CHECK(c.slanted && c.back == cabinets::Back::Closed && c.matched == 1);
    CHECK(std::fabs(b.width_m.v / b.height_m.v - c.width / c.height) < 1e-6);
    CHECK(b.slant_degrees.v > 0.0 && b.miked < c.speaker_count && c.place[b.miked].y < 0.5);
    CHECK(4.0 * b.litres_per_speaker.v < 1000.0 * b.width_m.v * b.height_m.v * b.depth_m.v);
    // Closed-box resonance (Small 1972): where a 4x12's thump is.
    const double fc = m.fs_hz.v * std::sqrt(1.0 + m.vas_litres.v / b.litres_per_speaker.v);
    CHECK(fc > 100.0 && fc < 150.0);
}

double at(const std::vector<float>& hz, const std::vector<float>& db, double f) {
    std::size_t best = 0;
    for (std::size_t i = 1; i < hz.size(); ++i)
        if (std::fabs(hz[i] - f) < std::fabs(hz[best] - f)) best = i;
    return db[best];
}

void response() {
    std::vector<float> hz;
    for (double f = 40.0; f <= 16000.0; f *= std::exp2(1.0 / 24.0)) hz.push_back(static_cast<float>(f));
    std::vector<float> db(hz.size(), 0.0f);
    CabSetup s;
    s.cabinet = 7;
    s.mic = 3;  // condenser, far: the least of the microphone and of proximity
    s.distance_cm = cabinets::kMaxDistanceCm;
    const bool ok = miked_magnitude_db(s, hz.data(), db.data(), static_cast<std::uint32_t>(hz.size()));
    CHECK(ok);
    if (!ok) return;

    double power = 0.0, presence = -200.0;
    int n = 0;
    for (std::size_t i = 0; i < hz.size(); ++i) {
        CHECK(std::isfinite(db[i]));
        if (hz[i] >= 100.0f && hz[i] <= 5000.0f) {
            power += std::pow(10.0, db[i] / 10.0);
            ++n;
        }
        if (hz[i] >= 2000.0f && hz[i] <= 3500.0f) presence = std::max(presence, static_cast<double>(db[i]));
    }
    CHECK(std::fabs(10.0 * std::log10(power / n)) < 1.0);  // cab_model.h's level
    CHECK(presence > at(hz, db, 1300.0) + 4.0);
    CHECK(at(hz, db, 10000.0) < presence - 15.0);
    CHECK(at(hz, db, 40.0) < at(hz, db, 130.0) - 6.0);

    // Matched is Broad 75.
    std::vector<float> named(hz.size(), 0.0f);
    s.speaker = 1;
    CHECK(miked_magnitude_db(s, hz.data(), named.data(), static_cast<std::uint32_t>(hz.size())));
    CHECK(named == db);
}

}  // namespace

int main() {
    parts();
    response();
    if (failures == 0) std::printf("slant 4x12 and broad 75: ok\n");
    return failures == 0 ? 0 : 1;
}
