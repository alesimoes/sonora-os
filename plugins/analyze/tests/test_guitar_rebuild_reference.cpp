// SPDX-License-Identifier: GPL-3.0-or-later
//
// Guitar Rebuild reference (ADR-0379 §3, plan §7): a synthetic mix of a
// sustained side-only "guitar" (steady partials) and a percussive centre
// (broadband bursts). HPSS plus the side weight gives a target within 2 dB of
// the clean guitar stem's in 150 Hz-5 kHz; the low region is kept at the
// guitar's own level; no target is further than 6 dB from the guitar.
#include <cmath>
#include <cstdio>

#include "gr_reference.h"
#include "guitar_rebuild_synth.h"

using namespace sonora::analyze;
using namespace sonora::analyze::guitar_rebuild;
using namespace sonora::analyze::test;
namespace api = sonora::api;

namespace {

constexpr double kSeconds = 8.0;

// Partials of a few notes with a falling spectrum, in antiphase on L and R.
StereoBuffer guitar_stem() {
    std::vector<double> f;
    for (double f0 : {110.0, 165.0, 220.0, 247.0})
        for (int h = 1; h * f0 < 6000.0; ++h) f.push_back(h * f0);
    MonoBuffer s = sine_comb(f, 0.004, kSeconds, 21);
    StereoBuffer out;
    out.rate = kSynthRate;
    out.l = s.samples;
    out.r.resize(s.samples.size());
    for (std::size_t i = 0; i < s.samples.size(); ++i) out.r[i] = -s.samples[i];
    return out;
}

// Noise bursts every 0.25 s, 15 ms long, the same on both channels.
void add_kit(StereoBuffer& mix) {
    Rng rng(77);
    const std::size_t period = static_cast<std::size_t>(0.25 * kSynthRate), len = static_cast<std::size_t>(0.015 * kSynthRate);
    for (std::size_t start = 0; start + len < mix.frames(); start += period)
        for (std::size_t i = 0; i < len; ++i) {
            const float v = static_cast<float>(1.0 * rng.uniform() * std::exp(-6.0 * double(i) / double(len)));
            mix.l[start + i] += v;
            mix.r[start + i] += v;
        }
}

void test_hpss_side_target_matches_stem() {
    const StereoBuffer stem = guitar_stem();
    StereoBuffer mix = stem;
    add_kit(mix);
    StereoBuffer iso_mix, iso_stem;
    std::string err;
    check(isolate_reference(mix, IsolateMode::Hpss, iso_mix, err), "mix isolated: " + err);
    check(isolate_reference(stem, IsolateMode::None, iso_stem, err), "stem passed through: " + err);
    SignalMeasure a, b;
    check(measure_reference(iso_mix, a, err), "mix measured: " + err);
    check(measure_reference(iso_stem, b, err), "stem measured: " + err);
    // Level of the stem against the kit: the bursts are far above the guitar, so
    // without HPSS this would be off by tens of dB.
    for (std::size_t i = static_cast<std::size_t>(api::RebuildRegion::Body); i <= static_cast<std::size_t>(api::RebuildRegion::Bite); ++i)
        check(std::fabs(a.m.band_db[i] - b.m.band_db[i]) < 2.0,
              "region " + std::to_string(i) + " within 2 dB of the clean stem (" + std::to_string(a.m.band_db[i]) + " vs " +
                  std::to_string(b.m.band_db[i]) + ")");
    SignalMeasure raw, plain;
    check(measure_signal(mix, raw, err) && measure_signal(stem, plain, err), "mix and stem measured without isolating: " + err);
    double worst = 0.0;
    for (std::size_t i = 1; i <= 4; ++i) worst = std::max(worst, std::fabs(raw.m.band_db[i] - plain.m.band_db[i]));
    check(worst > 2.0, "(without HPSS the kit would have spoiled it: " + std::to_string(worst) + " dB)");
}

void test_side_weight() {
    StereoBuffer both = guitar_stem();
    StereoBuffer centre;
    centre.rate = kSynthRate;
    centre.l = centre.r = both.l;  // the same partials, in the middle
    const StereoBuffer ws = weight_toward_side(both), wc = weight_toward_side(centre);
    double es = 0.0, ec = 0.0;
    for (std::size_t i = 0; i < ws.frames(); ++i) es += double(ws.l[i]) * ws.l[i], ec += double(wc.l[i]) * wc.l[i];
    const double d = 10.0 * std::log10(es / ec);
    check(std::fabs(d - 20.0 * std::log10(kRefSideWeight / kRefMidWeight)) < 0.1, "side counts 9.5 dB more than centre (got " + std::to_string(d) + ")");
}

void test_target_rules() {
    SignalMeasure cur, ref;
    for (std::size_t i = 0; i < api::kRebuildRegionCount; ++i) {
        cur.m.band_db[i] = -20.0;
        ref.m.band_db[i] = -20.0 + (i == 3 ? 9.0 : (i == 0 ? 4.0 : -2.0));
    }
    std::vector<std::string> notes;
    const api::RebuildMeasure t = target_from_reference(ref, cur, notes);
    check(t.band_db[0] == cur.m.band_db[0], "low region keeps the guitar's own level");
    check(std::fabs(t.band_db[3] - cur.m.band_db[3]) < api::kMaxRebuildTargetDb, "presence limited to 6 dB");
    check(std::fabs(t.band_db[3] - cur.m.band_db[3] - 6.0) < 1e-3, "at the limit");
    check(std::fabs(t.band_db[2] - (-22.0)) < 1e-9, "inside the limit it follows the reference");
    check(notes.size() == 1 && notes[0].find("presence") != std::string::npos, "the clamp is said in a note");
}

}  // namespace

int main() {
    test_hpss_side_target_matches_stem();
    test_side_weight();
    test_target_rules();
    if (failures() == 0) std::puts("dsp_guitar_rebuild_reference: ok");
    return failures() == 0 ? 0 : 1;
}
