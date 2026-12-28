// SPDX-License-Identifier: GPL-3.0-or-later
// The 2x12 closed cabinet and the solid 100 speaker: the parts against the
// catalogue's stated figures, and the response computed from them.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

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

using namespace sonora;
using namespace sonora::native::cab;

constexpr std::uint32_t kCabinet = 11, kSpeaker = 6;

std::uint32_t points(const SpeakerModel& m) {
    std::uint32_t n = 0;
    while (n < kMaxCurvePoints && m.on_axis[n].hz > 0.0) ++n;
    return n;
}

// Linear in log frequency between the points.
double curve_db(const SpeakerModel& m, double hz) {
    const std::uint32_t n = points(m);
    for (std::uint32_t i = 1; i < n; ++i) {
        const CurvePoint &a = m.on_axis[i - 1], &b = m.on_axis[i];
        if (hz <= b.hz) return a.db + (b.db - a.db) * std::log(hz / a.hz) / std::log(b.hz / a.hz);
    }
    return n != 0 ? m.on_axis[n - 1].db : 0.0;
}

void speaker_figures() {
    const SpeakerModel m = solid_100();
    const cabinets::SpeakerInfo& stated = cabinets::kSpeakers[kSpeaker - 1];
    CHECK(m.fs_hz.v == stated.resonance_hz);
    CHECK(m.fs_hz.origin == dsp::Origin::Sourced);
    CHECK(m.q_total.v > 0.0 && m.vas_litres.v > 0.0);
    CHECK(2.0 * m.cone_radius_m.v < stated.inches * 0.0254);
    CHECK(m.cone_depth_m.v > 0.0 && m.breakup_hz.v > m.fs_hz.v);

    CHECK(points(m) >= 8);
    for (std::uint32_t i = 1; i < points(m); ++i) CHECK(m.on_axis[i].hz > m.on_axis[i - 1].hz);
    const double mid = curve_db(m, 1000.0);
    CHECK(curve_db(m, stated.low_hz) - mid > -6.0);
    CHECK(curve_db(m, stated.high_hz) - mid > -6.0);
    CHECK(curve_db(m, 2.0 * stated.high_hz) - mid < -20.0);
}

void box_figures() {
    const BoxModel b = closed_2x12();
    const cabinets::CabinetInfo& c = *cabinets::cabinet(kCabinet);
    CHECK(std::fabs(b.width_m.v / b.height_m.v - c.width / c.height) < 0.01);
    CHECK(b.litres_per_speaker.v > 0.0);
    // The air inside cannot exceed the outside.
    CHECK(c.speaker_count * b.litres_per_speaker.v < 1000.0 * b.width_m.v * b.height_m.v * b.depth_m.v);
    CHECK(b.leak_q.v > 0.0 && b.slant_degrees.v == 0.0);
    CHECK(b.miked < c.speaker_count);
}

void response() {
    CabSetup s;
    s.cabinet = kCabinet;
    s.speaker = kSpeaker;
    const float hz[] = {40.0f, 130.0f, 1000.0f, 2400.0f, 12000.0f};
    float db[5] = {};
    const bool ok = miked_magnitude_db(s, hz, db, 5);
    CHECK(ok);
    if (!ok) return;
    for (const float v : db) CHECK(std::isfinite(v));
    // Sealed: the resonance rises to fs * sqrt(1 + Vas / Vb), about 127 Hz,
    // and the response falls below it.
    CHECK(db[1] - db[0] > 10.0f);
    CHECK(db[3] - db[4] > 15.0f);
    CHECK(std::fabs(db[2]) < 12.0f);
    const std::vector<float> ir = miked_response(s);
    CHECK(!ir.empty());
    for (const float v : ir) CHECK(std::isfinite(v));
}
}  // namespace

int main() {
    speaker_figures();
    box_figures();
    response();
    return failures == 0 ? 0 : 1;
}
