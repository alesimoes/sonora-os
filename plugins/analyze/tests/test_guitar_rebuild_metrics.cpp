// SPDX-License-Identifier: GPL-3.0-or-later
//
// Guitar Rebuild metrics (ADR-0379 §3, plan §7): shaped synthetic signals, the
// numbers they must give. A band moves its own region's level; a resonance
// shows in the probe at its place; a bump at 300 Hz moves the mud index; the
// measure does not depend on level; mono bass is correlated; bad input is
// refused with a reason.
#include <cmath>
#include <cstdio>
#include <limits>

#include "gr_metrics.h"
#include "guitar_rebuild_synth.h"

using namespace sonora::analyze;
using namespace sonora::analyze::guitar_rebuild;
using namespace sonora::analyze::test;
namespace api = sonora::api;

namespace {

constexpr double kSeconds = 8.0;
std::vector<Part> flat() { return {{80, 9000}}; }
constexpr std::size_t iBody = static_cast<std::size_t>(api::RebuildRegion::Body);
constexpr std::size_t iLowMid = static_cast<std::size_t>(api::RebuildRegion::LowMid);
constexpr std::size_t iPres = static_cast<std::size_t>(api::RebuildRegion::Presence);

SignalMeasure measure(const StereoBuffer& b) {
    SignalMeasure m;
    std::string err;
    check(measure_signal(b, m, err), "measured: " + err);
    return m;
}

void test_region_follows_its_band() {
    const SignalMeasure a = measure(bus_from(flat(), 0.1, kSeconds, 1));
    const SignalMeasure b = measure(bus_from({{80, 150}, {150, 500, 6.0}, {500, 9000}}, 0.1, kSeconds, 1));
    // Same noise, the body part 6 dB up: body against low-mid moves by 6 dB.
    const double moved = (b.m.band_db[iBody] - a.m.band_db[iBody]) - (b.m.band_db[iLowMid] - a.m.band_db[iLowMid]);
    check(std::fabs(moved - 6.0) < 0.7, "a +6 dB body part moves the body region 6 dB (got " + std::to_string(moved) + ")");
}

void test_level_does_not_matter() {
    const StereoBuffer loud = bus_from(flat(), 0.2, kSeconds, 2);
    StereoBuffer quiet = loud;
    for (auto& v : quiet.l) v *= 0.1f;
    for (auto& v : quiet.r) v *= 0.1f;
    const SignalMeasure a = measure(loud), b = measure(quiet);
    for (std::size_t i = 0; i < api::kRebuildRegionCount; ++i)
        check(std::fabs(a.m.band_db[i] - b.m.band_db[i]) < 0.05, "band_db is loudness-normalised, region " + std::to_string(i));
    check(std::fabs((a.lufs - b.lufs) - 20.0) < 0.1, "20 dB louder reads 20 LU louder");
    check(std::fabs(a.m.crest_db - b.m.crest_db) < 0.01, "crest is a ratio");
}

void test_resonance_probe() {
    const SignalMeasure plain = measure(bus_from(flat(), 0.1, kSeconds, 3));
    const SignalMeasure res = measure(bus_from({{80, 3200}, {3200, 3450, 9.0}, {3450, 9000}}, 0.1, kSeconds, 3));
    check(plain.resonance_db < 1.5, "no resonance in a smooth spectrum (got " + std::to_string(plain.resonance_db) + ")");
    check(res.resonance_db > 3.0, "an injected 3.3 kHz resonance is found (got " + std::to_string(res.resonance_db) + ")");
    check(res.resonance_hz > 3150.0 && res.resonance_hz < 3500.0, "and placed near 3.3 kHz (got " + std::to_string(res.resonance_hz) + ")");
    check(res.m.harsh_index_db > plain.m.harsh_index_db + 2.0, "and the harsh index rises");
    check(res.prominence_db.size() == kProbePoints, "one prominence value per probe point");
}

void test_mud_index() {
    const SignalMeasure plain = measure(bus_from(flat(), 0.1, kSeconds, 4));
    const SignalMeasure bump = measure(bus_from({{80, 250}, {250, 350, 8.0}, {350, 9000}}, 0.1, kSeconds, 4));
    check(bump.m.mud_index_db > plain.m.mud_index_db + 1.5, "a 300 Hz bump raises the mud index");
    const SignalMeasure dull = measure(bus_from({{80, 1000}, {1000, 4000, -8.0}, {4000, 9000}}, 0.1, kSeconds, 4));
    check(dull.m.mud_index_db > plain.m.mud_index_db + 3.0, "a dull 1-4 kHz does too (index is relative to it)");
}

void test_stereo_figures() {
    const SignalMeasure mono = measure(mono_bus(flat(), 0.1, kSeconds, 5));
    check(mono.low_mono_correlation > 0.999, "a mono bus is fully correlated below 300 Hz");
    check(mono.m.side_db[iPres] < -80.0, "a mono bus has no side");
    const SignalMeasure wide = measure(bus_from(flat(), 0.1, kSeconds, 5, -3.0));
    const SignalMeasure narrow = measure(bus_from(flat(), 0.1, kSeconds, 5, -9.0));
    check(std::fabs((wide.m.side_db[iPres] - narrow.m.side_db[iPres]) - 6.0) < 0.5, "a side 6 dB stronger reads 6 dB stronger");
    check(wide.m.side_db[iPres] > -15.0 && wide.m.side_db[iPres] < 0.0, "and a believable side-to-mid figure");
    check(wide.low_mono_correlation > 0.99, "lows of that bus stay mono");
    // L and R unrelated below 300 Hz: correlation near zero.
    StereoBuffer apart = bus_from({{80, 9000}}, 0.1, kSeconds, 6);
    apart.r = bus_from({{80, 9000}}, 0.1, kSeconds, 7).l;
    check(std::fabs(measure(apart).low_mono_correlation) < 0.3, "unrelated lows read near zero correlation");
}

void test_refusals() {
    SignalMeasure m;
    std::string err;
    StereoBuffer shortb = bus_from(flat(), 0.1, 0.2, 8);
    check(!measure_signal(shortb, m, err) && !err.empty(), "too short is refused with a reason");
    StereoBuffer silent;
    silent.l.assign(48000, 0.0f);
    silent.r.assign(48000, 0.0f);
    err.clear();
    check(!measure_signal(silent, m, err) && err.find("silent") != std::string::npos, "silence is refused");
    StereoBuffer bad = bus_from(flat(), 0.1, 2.0, 9);
    bad.l[1000] = std::numeric_limits<float>::quiet_NaN();
    err.clear();
    check(!measure_signal(bad, m, err) && err.find("number") != std::string::npos, "NaN is refused");
}

}  // namespace

int main() {
    test_region_follows_its_band();
    test_level_does_not_matter();
    test_resonance_probe();
    test_mud_index();
    test_stereo_figures();
    test_refusals();
    if (failures() == 0) std::puts("dsp_guitar_rebuild_metrics: ok");
    return failures() == 0 ? 0 : 1;
}
