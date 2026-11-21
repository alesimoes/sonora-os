// SPDX-License-Identifier: GPL-3.0-or-later
//
// Hit selection and the eight drum feature families (ADR-0325 §1), with known
// truth: a synthetic kick or snare through a native chain whose one stage is
// the only thing that changed (plan ai.tone_match_drums_neural §7, one-factor
// tests). Each family has its own assertion, and the families that must not
// move are checked not to. No ear, no hardware, no wall clock.
#include <cmath>

#include "drum_hit_features.h"
#include "drum_hits.h"
#include "drum_synth.h"

using namespace sonora::analyze;
using namespace sonora::analyze::test;
namespace dr = sonora::analyze::drum;

namespace {

constexpr double kSeconds = 10.0;

HitMap hit_map(const MonoBuffer& b, InstrumentClass c, bool mix = false) {
    dr::ClassHitExtractor ex(mix);
    HitMap m;
    std::string err;
    if (!ex.extract(b.samples.data(), b.samples.size(), 0.0, c, m, err)) std::fprintf(stderr, "extract: %s\n", err.c_str());
    return m;
}

FeatureSet feats(const MonoBuffer& b, InstrumentClass c) {
    return dr::measure_hits(b.samples, dr::used_onset_samples(hit_map(b, c), 0.0), c);
}

double v(const FeatureSet& s, const char* fam, const char* id, std::size_t i = 0) { return value_of(s, fam, id, i); }

MonoBuffer through(const MonoBuffer& in, std::vector<ProposalStep> steps) {
    MonoBuffer out;
    check(render_through(chain_of(std::move(steps)), in, out), "chain renders");
    return out;
}

ProposalStep eq_bell(int bell, double freq, double gain, double q = 1.0) {
    const std::string n = "bell" + std::to_string(bell);
    return step("eq", {{n + "_on", 1.0}, {n + "_freq", freq}, {n + "_gain", gain}, {n + "_q", q}});
}

const MonoBuffer& kick() {
    static const MonoBuffer b = synth_kicks(KickVoice{}, kSeconds, 3);
    return b;
}
const MonoBuffer& snare() {
    static const MonoBuffer b = synth_snares(SnareVoice{}, kSeconds, 5);
    return b;
}

// ---- hit selection -------------------------------------------------------

void test_hits_clean_kick() {
    const HitMap m = hit_map(kick(), InstrumentClass::Kick);
    check(m.hits.size() >= 10, "all twelve kicks are found (" + std::to_string(m.hits.size()) + ")");
    check(m.used() == kDefaultCleanHits, "the eight cleanest are used (" + std::to_string(m.used()) + ")");
    for (const Hit& h : m.hits)
        check(h.used == h.reason.empty(), "a used hit has no reason and an unused one has");
    // Onsets of a 0.8 s grid with 10 ms of jitter.
    for (const Hit& h : m.hits) {
        const double k = (h.onset_s - 0.5) / 0.8;
        check(std::fabs(k - std::round(k)) * 0.8 < 0.02, "onset " + std::to_string(h.onset_s) + " is on the grid");
    }
    check(has_enough_hits(m), "enough hits");
}

void test_hits_dense_pattern_excludes() {
    // Hits 0.2 s apart sit inside each other's 400 ms window: none is clean.
    const MonoBuffer b = synth_kicks(KickVoice{}, 8.0, 3, 0.2);
    const HitMap m = hit_map(b, InstrumentClass::Kick);
    check(!has_enough_hits(m), "a double-kick run leaves too few clean hits");
    bool says = false;
    for (const Hit& h : m.hits) says = says || h.reason == "another onset in the window";
    check(says, "the reason is shown as the window says it");
}

void test_hits_too_few() {
    const MonoBuffer b = synth_kicks(KickVoice{}, 5.5, 3, 1.6);  // 0.5, 2.1, 3.7
    check(!has_enough_hits(hit_map(b, InstrumentClass::Kick)), "three hits are too few");
}

void test_hits_class_mismatch() {
    dr::ClassHitExtractor ex(false);
    HitMap m;
    std::string err;
    check(!ex.extract(snare().samples.data(), snare().samples.size(), 0.0, InstrumentClass::Kick, m, err) &&
              err.find("class mismatch") != std::string::npos,
          "a snare track under Kick is a mismatch: " + err);
    check(hit_map(snare(), InstrumentClass::Snare).used() == kDefaultCleanHits, "the snare is a snare");
}

void test_hits_mix_crash_and_class() {
    // Kicks and snares between them, hats, bass and a crash at 3.1 s.
    // Snares half a beat after the kicks.
    const MonoBuffer drums = add_buffers(kick(), synth_hits(SnareVoice{}, add_snare, kSeconds, 7, 0.8, 0.9));
    const MonoBuffer mix = add_buffers(drums, synth_bed(kSeconds, 13));
    const HitMap km = hit_map(mix, InstrumentClass::Kick, true);
    check(km.hits.size() >= 8, "kicks are found in the mix (" + std::to_string(km.hits.size()) + ")");
    bool crash = false;
    for (const Hit& h : km.hits) crash = crash || (!h.used && h.reason == "cymbal crash in the window");
    check(crash, "a kick with the crash in its window is excluded for it");
    for (const Hit& h : km.hits) {
        const double k = (h.onset_s - 0.5) / 0.8;
        check(std::fabs(k - std::round(k)) * 0.8 < 0.02, "every kick hit of the mix is a kick, not a snare");
    }
}

// ---- one-factor feature tests ---------------------------------------------

void test_attack() {
    const FeatureSet base = feats(kick(), InstrumentClass::Kick);
    // Speed 4: the boost lasts a few ms. At the default speed it covers the
    // whole rise of a 60 Hz body, and peak and 50 ms RMS grow together.
    const FeatureSet f = feats(through(kick(), {step("transient", {{"attack", 12.0}, {"speed", 4.0}})}), InstrumentClass::Kick);
    check(v(f, "attack", "prominence_db") > v(base, "attack", "prominence_db") + 1.5,
          "transient attack +12 raises the prominence");
    check(std::fabs(v(f, "decay", "t20_ms") / v(base, "decay", "t20_ms") - 1.0) < 0.25, "and leaves the decay alone");
}

void test_body_level_and_f0() {
    const FeatureSet base = feats(kick(), InstrumentClass::Kick);
    // The level is a share of the early spectrum. The synthetic kick's body is
    // already 1.2 dB below all of it, so neither a boost nor a louder click has
    // room to move it; the snare, whose wires carry real energy, does. The
    // generator is the one-factor test: the same snare with wires three times
    // as loud has a smaller body share and the same pitch.
    const FeatureSet sbase = feats(snare(), InstrumentClass::Snare);
    SnareVoice wiry;
    wiry.wires = 1.5;
    const FeatureSet swiry = feats(synth_snares(wiry, kSeconds, 5), InstrumentClass::Snare);
    check(v(swiry, "body", "level_db") < v(sbase, "body", "level_db") - 2.0, "louder wires lower the body's share");
    check(std::fabs(v(swiry, "body", "f0_hz") / v(sbase, "body", "f0_hz") - 1.0) < 0.05, "and leave the body pitch");
    KickVoice higher;
    higher.body_hz = 75.0;
    const FeatureSet other = feats(synth_kicks(higher, kSeconds, 3), InstrumentClass::Kick);
    const double ratio = v(other, "body", "f0_hz") / v(base, "body", "f0_hz");
    check(std::fabs(ratio - 1.25) < 0.08, "a drum tuned 25 % higher reads 25 % higher (" + std::to_string(ratio) + ")");
    SnareVoice s2;
    s2.body_hz = 230.0;
    const double r2 = v(feats(synth_snares(s2, kSeconds, 5), InstrumentClass::Snare), "body", "f0_hz") /
                      v(feats(snare(), InstrumentClass::Snare), "body", "f0_hz");
    check(std::fabs(r2 - 1.15) < 0.06, "the snare body f0 follows the tuning (" + std::to_string(r2) + ")");
}

void test_sub() {
    const FeatureSet base = feats(kick(), InstrumentClass::Kick);
    const FeatureSet f = feats(through(kick(), {eq_bell(1, 45.0, 9.0, 1.5)}), InstrumentClass::Kick);
    check(v(f, "sub", "level_db") > v(base, "sub", "level_db") + 2.0, "a bell at 45 Hz raises the sub level");
    // A share of the total, so the click falls by what the sub and the body
    // gained (3.5 dB measured); it does not rise.
    check(v(f, "click_wires", "level_db") <= v(base, "click_wires", "level_db") + 0.5 &&
              v(f, "click_wires", "level_db") > v(base, "click_wires", "level_db") - 5.0,
          "and the click only gives up its share");
}

void test_click_and_wires() {
    const FeatureSet base = feats(kick(), InstrumentClass::Kick);
    const FeatureSet f = feats(through(kick(), {eq_bell(3, 4000.0, 9.0, 0.7)}), InstrumentClass::Kick);
    check(v(f, "click_wires", "level_db") > v(base, "click_wires", "level_db") + 2.0, "a bell at 4 kHz raises the click");
    check(std::fabs(v(f, "decay", "t20_ms") / v(base, "decay", "t20_ms") - 1.0) < 0.25, "and leaves the decay alone");
    const FeatureSet sb = feats(snare(), InstrumentClass::Snare);
    const FeatureSet sf = feats(through(snare(), {eq_bell(3, 5000.0, 9.0, 0.5)}), InstrumentClass::Snare);
    check(v(sf, "click_wires", "level_db") > v(sb, "click_wires", "level_db") + 2.0, "a bell at 5 kHz raises the wires");
    check(v(sb, "click_wires", "flatness") > 0.0 && v(sb, "click_wires", "flatness") <= 1.0, "the flatness is a ratio");
}

void test_ring() {
    const FeatureSet base = feats(snare(), InstrumentClass::Snare);
    const FeatureSet f = feats(through(snare(), {eq_bell(2, 340.0, 12.0, 8.0)}), InstrumentClass::Snare);
    check(v(f, "ring", "level_db") > v(base, "ring", "level_db") + 2.0, "a narrow bell on a partial raises the ring");
    check(std::fabs(v(f, "body", "f0_hz") / v(base, "body", "f0_hz") - 1.0) < 0.05, "and leaves the body pitch");
}

void test_decay() {
    const FeatureSet base = feats(kick(), InstrumentClass::Kick);
    const FeatureSet f = feats(
        through(kick(), {step("gate", {{"threshold", -14.0}, {"range", -40.0}, {"hold", 5.0}, {"release", 30.0}})}),
        InstrumentClass::Kick);
    check(v(f, "decay", "t20_ms") < 0.8 * v(base, "decay", "t20_ms"),
          "a gate shortens the decay (" + std::to_string(v(f, "decay", "t20_ms")) + " vs " +
              std::to_string(v(base, "decay", "t20_ms")) + " ms)");
    // The click's level is a share of the early spectrum, so a gate that takes
    // the body's tail away raises it a little (2.5 dB measured).
    check(std::fabs(v(f, "click_wires", "level_db") - v(base, "click_wires", "level_db")) < 4.0, "and the click only gains its share");
}

void test_hit_spectrum() {
    const FeatureSet base = feats(kick(), InstrumentClass::Kick);
    const FeatureSet f = feats(through(kick(), {eq_bell(3, 4000.0, 9.0, 0.7)}), InstrumentClass::Kick);
    const std::vector<double>& a = base.find("hit_spectrum", "fine_db")->values;
    const std::vector<double>& b = f.find("hit_spectrum", "fine_db")->values;
    // 4 kHz is band 12 * log2(4000 / 30) = 84.
    check(b[84] - a[84] > 3.0, "the 4 kHz bands of the hit spectrum rise");
    check(std::fabs(b[10] - a[10]) < 1.0, "the 60 Hz bands do not");
    check(a.size() == std::size_t(kHitBands), "104 bands");
}

void test_saturation() {
    const FeatureSet base = feats(snare(), InstrumentClass::Snare);
    const FeatureSet f = feats(through(snare(), {step("saturator", {{"drive", 24.0}, {"quality", 1.0}})}), InstrumentClass::Snare);
    check(v(f, "saturation", "crest_db") < v(base, "saturation", "crest_db") - 1.0, "drive lowers the crest");
    check(f.find("saturation", "h2_h3_db")->valid, "the harmonics are measured");
}

void test_cut_hit_is_not_measured() {
    const std::vector<float> x(1000, 0.1f);
    const FeatureSet s = dr::measure_hit(x, 500, InstrumentClass::Kick);
    check(!s.find("attack", "rise_ms")->valid, "a hit cut by the end of the file stays invalid");
}

}  // namespace

int main() {
    test_hits_clean_kick();
    test_hits_dense_pattern_excludes();
    test_hits_too_few();
    test_hits_class_mismatch();
    test_hits_mix_crash_and_class();
    test_attack();
    test_body_level_and_f0();
    test_sub();
    test_click_and_wires();
    test_ring();
    test_decay();
    test_hit_spectrum();
    test_saturation();
    test_cut_hit_is_not_measured();
    if (failures() == 0) std::puts("drum features: all passed");
    return failures() == 0 ? 0 : 1;
}
