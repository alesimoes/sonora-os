// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tonematch feature extractors (ADR-0309 §2), one characteristic at a
// time: the synthetic DI goes through the real native chain with ONE thing
// changed, and the feature that thing owns must move the way physics says
// (plan §7). Also: validity (an unmeasurable value is invalid, never zero),
// refusals, determinism, the resampler, and a golden regression of the
// feature sets of four fixed signals.
//
//   test_analyze_tonematch_features [--write-golden DIR]
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

#include "sonora/json/json.h"
#include "tone_audio.h"
#include "tonematch_synth.h"

using namespace sonora::analyze;
using namespace sonora::analyze::test;
namespace tmt = sonora::analyze::tonematch;

namespace {

constexpr double kSeconds = 14.0;  // 8 notes: six loud, two soft

const MonoBuffer& di() {
    static const MonoBuffer d = synth_di(kSeconds);
    return d;
}

ProposalStep sat(double drive, double shape = 0.0, double tone = 0.0) {
    return step("saturator", {{"drive", drive}, {"shape", shape}, {"tone", tone}, {"quality", 1.0}});
}

FeatureSet feat(const ChainProposal& c, const MonoBuffer& input = di()) {
    MonoBuffer out;
    FeatureSet f;
    check(render_through(c, input, out) && features_of(out, f), "render and measure");
    return f;
}

double hmean(const FeatureSet& f) {
    const FeatureValue* v = f.find("harmonics", "levels_db");
    double s = 0.0;
    for (double d : v->values) s += d;
    return s / double(v->values.size());
}

void test_resampler() {
    const double kPi = 3.14159265358979323846;
    MonoBuffer in;
    in.sample_rate = 44100.0;
    for (int i = 0; i < 44100; ++i) in.samples.push_back(static_cast<float>(0.5 * std::sin(2.0 * kPi * 1000.0 * i / 44100.0)));
    MonoBuffer out;
    std::string err;
    check(tmt::resample_mono(in, 48000.0, out, err), "resample ok");
    check(out.samples.size() == 48000, "resampled length follows the ratio");
    // Amplitude in the middle, away from the edges.
    double peak = 0.0;
    for (std::size_t i = 20000; i < 28000; ++i) peak = std::max(peak, std::fabs(double(out.samples[i])));
    check(std::fabs(20.0 * std::log10(peak / 0.5)) < 0.05, "resampler passband is flat to 0.05 dB at 1 kHz");
    // Tone stays at 1 kHz: count rising zero crossings in 0.5 s.
    int cross = 0;
    for (std::size_t i = 12001; i < 36000; ++i) cross += (out.samples[i - 1] < 0.0f && out.samples[i] >= 0.0f);
    check(cross == 500, "resampled tone keeps its frequency");
    MonoBuffer same;
    check(tmt::resample_mono(out, 48000.0, same, err) && same.samples == out.samples, "same rate copies");
    MonoBuffer bad;
    bad.sample_rate = 0.0;
    check(!tmt::resample_mono(bad, 48000.0, out, err), "a zero rate is refused");
}

void test_all_valid_and_deterministic() {
    FeatureSet a = feat(chain_of({sat(12.0)}));
    for (const auto& f : a.families)
        for (const auto& v : f.values) check(v.valid, "valid: " + f.family + "." + v.id);
    FeatureSet b = feat(chain_of({sat(12.0)}));
    bool same = true;
    for (std::size_t i = 0; i < a.families.size(); ++i)
        for (std::size_t j = 0; j < a.families[i].values.size(); ++j)
            same = same && a.families[i].values[j].values == b.families[i].values[j].values;
    check(same, "the same signal gives the same numbers");
    // The wire form is the contract's: strict parse of what we write.
    std::string text, err;
    sonora::json::write(feature_set_json(a), text, err);
    FeatureSet back;
    check(parse_feature_set(text, back, err), "the measured set parses back: " + err);
}

void test_refusals_and_invalid() {
    tmt::ToneFeatureExtractor ex;
    std::string err;
    FeatureSet f;
    MonoBuffer silent;
    silent.samples.assign(48000, 0.0f);
    check(!ex.extract(silent, guitar_profile(), f, err) && err.find("silent") != std::string::npos, "silence is refused, named");
    MonoBuffer bad = di();
    bad.samples[1000] = std::nanf("");
    check(!ex.extract(bad, guitar_profile(), f, err) && err.find("non-finite") != std::string::npos, "NaN is refused, named");
    MonoBuffer empty;
    check(!ex.extract(empty, guitar_profile(), f, err), "an empty buffer is refused");

    // One second of noise: spectrum, MFCC and fizz measure; no note, no envelope events.
    MonoBuffer noise;
    Rng rng(3);
    for (int i = 0; i < 48000; ++i) noise.samples.push_back(static_cast<float>(0.2 * rng.uniform()));
    check(ex.extract(noise, guitar_profile(), f, err), "noise measures");
    check(f.find("spectrum", "fine_db")->valid && f.find("timbre", "mfcc")->valid, "noise: spectrum and MFCC are valid");
    check(!f.find("harmonics", "levels_db")->valid && !f.find("harmonics", "odd_even_db")->valid &&
              !f.find("harmonics", "slope_db_per_10db")->valid,
          "noise: no note, the harmonic values are invalid, not zero");
    check(!f.find("dynamics", "decay_ms")->valid && !f.find("dynamics", "onset_sustain_db")->valid,
          "noise: no onset, the envelope events are invalid");
    // White noise is flat: the fizz flatness is near 1.
    check(f.find("fizz", "flatness")->values[0] > 0.5, "white noise has a flat HF spectrum");
    // One note: levels measure (needs two) -> invalid; a single note cannot be a slope.
    MonoBuffer one = synth_guitar({{0.2, 110.0, 0.5}}, 2.0, 5);
    check(ex.extract(one, guitar_profile(), f, err), "one note measures");
    check(!f.find("harmonics", "slope_db_per_10db")->valid, "one note: no slope");
}

// Spectra are measured after an RMS normalisation, so a boost somewhere lifts
// the level everywhere else a little; the metric removes each side's mean
// for the same reason. The checks compare a band with a far-away reference
// band (113 Hz), which a 1 kHz bell or an 800 Hz low-pass leaves alone.
double rel_to_far(const FeatureSet& f, int band) {
    const auto& v = f.find("spectrum", "fine_db")->values;
    return v[std::size_t(band)] - v[6];
}

// (i) post-EQ -> the fine spectrum, band by band.
void test_spectrum_follows_eq() {
    const int band = 43;  // 956-1013 Hz holds the 1 kHz bell
    const double base = rel_to_far(feat(chain_of({step("eq", {{"bell2_freq", 1000.0}, {"bell2_gain", 0.0}})})), band);
    double prev = -1e9;
    for (double g : {-6.0, 0.0, 6.0}) {
        const double d = rel_to_far(feat(chain_of({step("eq", {{"bell2_freq", 1000.0}, {"bell2_gain", g}})})), band) - base;
        std::printf("  bell %+4.1f dB: 1 kHz band moved %+.2f dB (against 113 Hz)\n", g, d);
        check(d > prev, "fine spectrum at 1 kHz rises with the bell's gain");
        check(std::fabs(d - g) < 1.0, "the 1 kHz band follows the bell within 1 dB");
        prev = d;
    }
}

// (ii) cab IR -> spectrum and cepstrum (MFCC): a one-pole low-pass IR at 800 Hz.
void test_cab_ir_moves_spectrum_and_mfcc() {
    const std::string dir = scratch_dir("features_ir");
    MonoBuffer ir;
    ir.sample_rate = 48000.0;
    const double p = std::exp(-2.0 * 3.14159265358979 * 800.0 / 48000.0);
    for (int n = 0; n < 400; ++n) ir.samples.push_back(static_cast<float>((1.0 - p) * std::pow(p, n)));
    check(write_wav(dir + "/lp.wav", ir), "write the IR");
    tmt::RenderResolvers res;
    res.ir_path = [&](const std::string& id) { return id == "lp" ? dir + "/lp.wav" : std::string(); };
    tmt::NativeChainRenderer renderer(res);
    ProposalStep cab = step("cab", {});
    cab.ir_id = "lp";
    MonoBuffer plain, shaped;
    FeatureSet a, b;
    check(render_through(chain_of({step("eq", {})}), di(), plain) && features_of(plain, a), "plain");
    check(render_through(chain_of({cab}), di(), shaped, &renderer) && features_of(shaped, b), "cab");
    // |H| of the one-pole at 1 kHz is -4.1 dB, at 113 Hz -0.1 dB.
    const double d = rel_to_far(b, 43) - rel_to_far(a, 43);
    std::printf("  800 Hz low-pass IR: 1 kHz band moved %+.2f dB (against 113 Hz), expected -4.0\n", d);
    check(std::fabs(d - -4.0) < 1.2, "the 1 kHz band droops by about 4 dB through the IR");
    const double mf = feature_distance(FeatureMetric::Euclidean, a.find("timbre", "mfcc")->values, b.find("timbre", "mfcc")->values);
    check(mf > 0.5, "the IR moves the MFCC (cepstrum) vector: distance " + std::to_string(mf));
}

// (iii) saturator drive -> harmonic levels and their slope with level.
void test_drive_moves_harmonics() {
    // The mean of all six levels is no measure of the drive: a symmetric
    // shaper raises the odd harmonics and takes the even ones (a plucked
    // string has them naturally) down, so the odd ones are what is read.
    // On a pure-sine DI the curve's harmonics are all there is. On the
    // plucked DI the string's own (random-phase) harmonics dominate at low
    // drive (measured: odd H3-H7 -16.2, -16.3, -16.7, -15.5 dB at 0, 6, 12,
    // 18 dB), so there the level slope is what moves.
    const MonoBuffer sines = synth_sine_di(8.0);
    double prev = -1e9, prev_slope = -1e9;
    for (double drive : {0.0, 6.0, 12.0, 18.0}) {
        const FeatureSet s = feat(chain_of({sat(drive)}), sines);
        const auto& v = s.find("harmonics", "levels_db")->values;
        const double m = (v[1] + v[3] + v[5]) / 3.0;
        const FeatureSet f = feat(chain_of({sat(drive)}));
        const double slope = value_of(f, "harmonics", "slope_db_per_10db");
        std::printf("  drive %4.1f: sine DI odd H3-H7 %.2f dB; plucked DI mean H2-H7 %.2f dB, slope %.2f, odd/even %.2f\n", drive, m,
                    hmean(f), slope, value_of(f, "harmonics", "odd_even_db"));
        check(m > prev + 0.3, "the odd harmonics rise with the drive (sine DI)");
        check(f.find("harmonics", "slope_db_per_10db")->valid && slope > prev_slope, "the level slope rises with the drive (plucked DI)");
        prev = m;
        prev_slope = slope;
    }
    // Soft notes distort less than loud ones in a static shaper: positive slope at a moderate drive.
    const FeatureSet f = feat(chain_of({sat(6.0)}));
    check(f.find("harmonics", "slope_db_per_10db")->valid && value_of(f, "harmonics", "slope_db_per_10db") > 1.0,
          "harmonic ratio grows with the note level (slope > 1 dB per 10 dB)");
}

// (iv) Shape (a biased curve) -> odd/even.
void test_shape_moves_odd_even() {
    // A pure-sine DI (the plucked DI has even harmonics of its own, which add
    // to the curve's with an arbitrary phase): the symmetric curve gives odd
    // harmonics only, the biased one adds even ones.
    const MonoBuffer sines = synth_sine_di(8.0);
    const double soft = value_of(feat(chain_of({sat(12.0, 0.0)}), sines), "harmonics", "odd_even_db");
    const double warm = value_of(feat(chain_of({sat(12.0, 1.0)}), sines), "harmonics", "odd_even_db");
    std::printf("  odd/even on a sine DI: soft %.2f dB, warm %.2f dB\n", soft, warm);
    check(warm < soft - 6.0, "the warm (biased) curve lowers the odd/even ratio by more than 6 dB");
}

// (v) drive -> dynamics: a static shaper flattens peaks and lengthens the decay.
void test_drive_moves_dynamics() {
    double prev_crest = 1e9, prev_decay = -1.0;
    for (double drive : {0.0, 12.0, 24.0}) {
        const FeatureSet f = feat(chain_of({sat(drive)}));
        const double crest = value_of(f, "dynamics", "crest_db"), decay = value_of(f, "dynamics", "decay_ms");
        std::printf("  drive %4.1f: crest %.2f dB, onset-sustain %.2f dB, decay %.0f ms\n", drive, crest,
                    value_of(f, "dynamics", "onset_sustain_db"), decay);
        check(crest < prev_crest, "crest falls with the drive");
        check(decay > prev_decay, "the 10-90 % decay lengthens with the drive");
        prev_crest = crest;
        prev_decay = decay;
    }
}

// (vi) Tone -> fizz: the shelf on what the curve adds lifts 5-12 kHz.
void test_tone_moves_fizz() {
    double prev = -1e9;
    for (double tone : {-12.0, 0.0, 12.0}) {
        const FeatureSet f = feat(chain_of({sat(18.0, 0.0, tone)}));
        const double lvl = value_of(f, "fizz", "level_db");
        std::printf("  tone %+5.1f: fizz level %.2f dB, flatness %.3f\n", tone, lvl, value_of(f, "fizz", "flatness"));
        check(lvl > prev + 1.0, "the fizz level rises with Tone");
        prev = lvl;
    }
}

std::string read_file(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

// The golden fixtures: the feature sets of four fixed signals. Figures go
// through a float on disk and libm differs a little between compilers, so
// they are compared to 1e-3 relative plus 1e-3 absolute, not by bytes.
struct GoldenCase {
    const char* name;
    ChainProposal chain;
};

void test_golden(const std::string& dir, bool write) {
    const std::vector<GoldenCase> cases = {
        {"clean", chain_of({step("eq", {})})},
        {"warm_drive12", chain_of({sat(12.0, 1.0)})},
        {"hard_drive24_bright", chain_of({sat(24.0, 2.0, 6.0)})},
        {"eq_scoop", chain_of({step("eq", {{"bell2_freq", 800.0}, {"bell2_gain", -9.0}, {"bell3_freq", 4000.0}, {"bell3_gain", 5.0}})})},
    };
    for (const auto& c : cases) {
        const FeatureSet f = feat(c.chain);
        const std::string path = dir + "/" + c.name + ".json";
        std::string text, err;
        sonora::json::write(feature_set_json(f), text, err);
        if (write) {
            std::ofstream(path, std::ios::binary) << text;
            continue;
        }
        FeatureSet want;
        check(parse_feature_set(read_file(path), want, err), std::string("golden parses: ") + path + ": " + err);
        for (const auto& fam : f.families)
            for (const auto& v : fam.values) {
                const FeatureValue* w = want.find(fam.family, v.id);
                check(w && w->valid == v.valid, std::string("golden validity: ") + c.name + " " + v.id);
                if (!w || !v.valid) continue;
                for (std::size_t i = 0; i < v.values.size(); ++i)
                    if (std::fabs(w->values[i] - v.values[i]) > 1e-3 * std::fabs(w->values[i]) + 1e-3) {
                        check(false, std::string("golden value: ") + c.name + " " + v.id + "[" + std::to_string(i) +
                                         "] want " + std::to_string(w->values[i]) + " got " + std::to_string(v.values[i]));
                        break;
                    }
            }
    }
}

}  // namespace

int main(int argc, char** argv) {
    std::string golden = TONEMATCH_GOLDEN_DIR;
    bool write = false;
    for (int i = 1; i + 1 < argc; ++i)
        if (!std::strcmp(argv[i], "--write-golden")) golden = argv[i + 1], write = true;
    test_resampler();
    test_all_valid_and_deterministic();
    test_refusals_and_invalid();
    test_spectrum_follows_eq();
    test_cab_ir_moves_spectrum_and_mfcc();
    test_drive_moves_harmonics();
    test_shape_moves_odd_even();
    test_drive_moves_dynamics();
    test_tone_moves_fizz();
    test_golden(golden, write);
    if (failures()) {
        std::fprintf(stderr, "%d check(s) failed\n", failures());
        return 1;
    }
    std::puts("tonematch features: all checks passed");
    return 0;
}
