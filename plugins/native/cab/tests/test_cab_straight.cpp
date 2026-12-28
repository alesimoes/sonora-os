// SPDX-License-Identifier: GPL-3.0-or-later
//
// The straight 4x12 with Warm 25 and Tight 20 (ADR-0417 section 5): the parts'
// figures, and the response they make through miked_magnitude_db(). The
// bounds on the response are what any closed guitar 4x12 does, wide enough to
// hold with any of the microphones' own shape; the points themselves are held
// by the model's far-field test, not here.
#include <cmath>
#include <cstdio>

#include "../src/cab_model.h"

using namespace sonora::native::cab;
namespace cabinets = sonora::cabinets;
using sonora::dsp::Origin;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return false;                                                        \
        }                                                                        \
    } while (0)

namespace {

constexpr std::uint32_t kStraight = 8;  // "cabinet"
constexpr std::uint32_t kTightChoice = 4;  // "speaker"

// The published curve at hz, straight lines on a log axis.
double at(const SpeakerModel& m, double hz) {
    for (std::uint32_t i = 1; i < kMaxCurvePoints && m.on_axis[i].hz > 0; ++i) {
        const CurvePoint &a = m.on_axis[i - 1], &b = m.on_axis[i];
        if (hz <= b.hz) return a.db + (b.db - a.db) * std::log(hz / a.hz) / std::log(b.hz / a.hz);
    }
    return 0.0;
}

bool speaker_figures(const SpeakerModel& m, const cabinets::SpeakerInfo& info) {
    CHECK(m.fs_hz.origin == Origin::Sourced && m.fs_hz.v == info.resonance_hz);
    // What the maker does not state is not passed off as read.
    CHECK(m.q_total.origin == Origin::Assumed && m.vas_litres.origin == Origin::Assumed);
    CHECK(m.q_total.v > 0.3 && m.q_total.v < 1.5 && m.vas_litres.v > 20 && m.vas_litres.v < 200);
    CHECK(m.cone_radius_m.v > 0.1 && m.cone_radius_m.v < info.inches * 0.0127);
    std::uint32_t n = 0;
    while (n < kMaxCurvePoints && m.on_axis[n].hz > 0) ++n;
    CHECK(n == kMaxCurvePoints);
    for (std::uint32_t i = 1; i < n; ++i) CHECK(m.on_axis[i].hz > m.on_axis[i - 1].hz);
    // The curve read agrees with the sheet's own words: sensitivity in the
    // middle (the sheet's figure is an average), little left an octave past
    // the stated range.
    CHECK(std::fabs(at(m, 1000.0) - info.sensitivity_db) < 4.0);
    CHECK(at(m, 2.0 * info.high_hz) < info.sensitivity_db - 12.0);
    CHECK(at(m, info.low_hz / 2.0) < info.sensitivity_db - 8.0);
    return true;
}

bool box_figures() {
    const BoxModel b = straight_4x12();
    CHECK(b.width_m.origin == Origin::Sourced && b.width_m.v == 0.770);
    CHECK(b.height_m.v == 0.755 && b.depth_m.v == 0.365 && b.slant_degrees.v == 0.0);
    // Four compartments of air cannot hold more than the outside does.
    CHECK(b.litres_per_speaker.v > 25 && 4000 * b.width_m.v * b.height_m.v * b.depth_m.v / 16 > b.litres_per_speaker.v);
    CHECK(b.miked < cabinets::cabinet(kStraight)->speaker_count);
    return true;
}

bool response(std::uint32_t speaker) {
    CabSetup s;
    s.cabinet = kStraight;
    s.speaker = speaker;
    const float hz[] = {30, 120, 1500, 2500, 10000};
    float db[5] = {};
    CHECK(miked_magnitude_db(s, hz, db, 5));
    for (float v : db) CHECK(std::isfinite(v) && std::fabs(v) < 60);
    CHECK(db[1] - db[0] > 8);   // a sealed box under its resonance
    CHECK(db[3] - db[2] > 2);   // the presence rise of the cone's break-up
    CHECK(db[3] - db[4] > 12);  // and the fall past 5 kHz
    const std::vector<float> h = miked_response(s);
    CHECK(!h.empty());
    for (float v : h) CHECK(std::isfinite(v));
    return true;
}

bool speakers_differ() {
    CabSetup warm, tight;
    warm.cabinet = tight.cabinet = kStraight;
    tight.speaker = kTightChoice;
    const float hz[] = {40, 800, 1500, 3300, 8000};
    float a[5] = {}, b[5] = {};
    CHECK(miked_magnitude_db(warm, hz, a, 5) && miked_magnitude_db(tight, hz, b, 5));
    double most = 0.0;
    for (int i = 0; i < 5; ++i) most = std::fmax(most, std::fabs(a[i] - b[i]));
    CHECK(most > 1.5);
    return true;
}

}  // namespace

int main() {
    const bool ok = speaker_figures(warm_25(), cabinets::kSpeakers[1]) &&
                    speaker_figures(tight_20(), cabinets::kSpeakers[kTightChoice - 1]) && box_figures() &&
                    response(0) && response(kTightChoice) && speakers_differ();
    if (ok) std::puts("ok");
    return ok ? 0 : 1;
}
