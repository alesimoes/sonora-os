// SPDX-License-Identifier: GPL-3.0-or-later
//
// The 2x12 open combo and its bell 15: the speaker's curve against the maker's
// stated range, the box against its own size, and the miked response where the
// cabinet model computes one. Exit 77 (skipped): the model is not there yet,
// so only the parts' figures were checked.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "../src/cab_model.h"

using namespace sonora;
using namespace sonora::native::cab;

namespace {

int failures = 0;

#define CHECK(c)                                                             \
    do {                                                                     \
        if (!(c)) {                                                          \
            std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                      \
        }                                                                    \
    } while (0)

constexpr std::uint32_t kCombo = 10, kBell = 5;
constexpr double kMidHz = 400.0;

std::uint32_t count(const SpeakerModel& s) {
    std::uint32_t n = 0;
    while (n < kMaxCurvePoints && s.on_axis[n].hz > 0.0) ++n;
    return n;
}

// The curve, straight lines on a logarithmic frequency axis, held at the ends.
double curve_db(const SpeakerModel& s, double hz) {
    const std::uint32_t n = count(s);
    if (hz <= s.on_axis[0].hz) return s.on_axis[0].db;
    for (std::uint32_t i = 1; i < n; ++i) {
        const CurvePoint &a = s.on_axis[i - 1], &b = s.on_axis[i];
        if (hz <= b.hz) return a.db + (b.db - a.db) * std::log(hz / a.hz) / std::log(b.hz / a.hz);
    }
    return s.on_axis[n - 1].db;
}

void check_speaker() {
    const SpeakerModel s = bell_15();
    const cabinets::SpeakerInfo& info = cabinets::kSpeakers[kBell - 1];
    CHECK(s.fs_hz.v == info.resonance_hz && s.fs_hz.origin == dsp::Origin::Sourced);
    CHECK(s.q_total.v > 0.3 && s.q_total.v < 1.5);
    CHECK(s.vas_litres.v > 20.0 && s.vas_litres.v < 150.0);
    CHECK(2.0 * s.cone_radius_m.v < info.inches * 0.0254);
    CHECK(s.cone_depth_m.v > 0.02 && s.cone_depth_m.v < s.cone_radius_m.v);
    CHECK(s.breakup_hz.v > s.fs_hz.v && s.breakup_hz.v < info.high_hz);

    const std::uint32_t n = count(s);
    CHECK(n >= 2);
    if (n < 2) return;
    for (std::uint32_t i = 1; i < n; ++i) CHECK(s.on_axis[i].hz > s.on_axis[i - 1].hz);
    const double mid = curve_db(s, kMidHz);
    // Inside the stated range at both ends of it, gone well outside it.
    CHECK(curve_db(s, info.low_hz) > mid - 6.0);
    CHECK(curve_db(s, info.high_hz) > mid - 6.0);
    CHECK(curve_db(s, info.low_hz / 2.0) < mid - 10.0);
    CHECK(curve_db(s, info.high_hz * 1.8) < mid - 10.0);
    // Our voicing: the upper-mid lift, and no spike.
    CHECK(curve_db(s, 2700.0) > mid + 3.0);
    for (std::uint32_t i = 0; i < n; ++i) CHECK(s.on_axis[i].db < mid + 8.0);
}

void check_box() {
    const BoxModel b = combo_2x12();
    const SpeakerModel s = bell_15();
    const cabinets::CabinetInfo& c = *cabinets::cabinet(kCombo);
    CHECK(c.back == cabinets::Back::Open && c.speaker_count == 2 && c.matched == kBell);
    CHECK(b.width_m.v == 0.702 && b.height_m.v == 0.556 && b.depth_m.v == 0.265);
    CHECK(std::abs(b.width_m.v / b.height_m.v - c.width / c.height) < 0.01);
    CHECK(4.0 * s.cone_radius_m.v < b.width_m.v && 2.0 * s.cone_radius_m.v < b.height_m.v);
    CHECK(s.cone_depth_m.v < b.depth_m.v);
    const double outer_litres = 1000.0 * b.width_m.v * b.height_m.v * b.depth_m.v;
    CHECK(b.litres_per_speaker.v > 0.0 && 2.0 * b.litres_per_speaker.v < outer_litres);
    CHECK(b.leak_q.v > 0.0 && b.leak_q.v < 7.0);
    CHECK(b.slant_degrees.v == 0.0 && b.miked < c.speaker_count);
}

bool magnitude(const CabSetup& setup, const std::vector<float>& hz, std::vector<float>& db) {
    db.assign(hz.size(), 0.0f);
    return miked_magnitude_db(setup, hz.data(), db.data(), static_cast<std::uint32_t>(hz.size()));
}

// False where the cabinet model computes nothing.
bool check_response() {
    const std::vector<float> hz = {30.0f, 100.0f, 400.0f, 1000.0f, 3000.0f, 12000.0f};
    enum { k30, k100, k400, k1000, k3000, k12000 };
    CabSetup setup;
    setup.cabinet = kCombo;
    std::vector<float> near_db, far_db, cap_db, surround_db;
    if (!magnitude(setup, hz, near_db)) return false;
    for (const float v : near_db) CHECK(std::isfinite(v));
    // No back and a 75 Hz cone: little is left an octave and more below.
    CHECK(near_db[k30] < near_db[k100] - 10.0f);
    CHECK(near_db[k12000] < near_db[k1000] - 10.0f);

    setup.distance_cm = cabinets::kMaxDistanceCm;
    CHECK(magnitude(setup, hz, far_db));
    // The proximity effect of a directional microphone falls away.
    CHECK(far_db[k100] - far_db[k1000] < near_db[k100] - near_db[k1000]);

    setup.distance_cm = cabinets::kDefaultDistanceCm;
    setup.position = 0;  // cap
    CHECK(magnitude(setup, hz, cap_db));
    setup.position = 4;  // surround
    CHECK(magnitude(setup, hz, surround_db));
    CHECK(cap_db[k3000] - cap_db[k400] > surround_db[k3000] - surround_db[k400]);

    const std::vector<float> ir = miked_response(setup);
    CHECK(!ir.empty());
    for (const float v : ir) CHECK(std::isfinite(v));
    return true;
}

}  // namespace

int main() {
    check_speaker();
    check_box();
    const bool computed = check_response();
    if (failures != 0) return 1;
    if (!computed) {
        std::puts("skipped: no miked response for the 2x12 combo (cab_model.cpp not written)");
        return 77;
    }
    return 0;
}
