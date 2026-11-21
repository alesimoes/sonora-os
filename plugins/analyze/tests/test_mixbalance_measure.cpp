// SPDX-License-Identifier: GPL-3.0-or-later
//
// What Mix Balance measures (ADR-0315 §2), against signals whose answer is
// known by construction: band shares of flat-density noise, the swing of a
// stepped level, a sine's crest and loudness, the masking cells of two
// tracks at a known gap, and the refusals (silence, mismatched tracks). The
// closed-form eq of the surrogate against the native eq it stands for, and
// the surrogate's bus against the real render of the same cut. The shipped
// provisional table and the reference target. A golden regression of the
// features of four fixed signals:
//
//   test_analyze_mixbalance_measure [--write-golden DIR]
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "mb_model.h"
#include "mb_targets.h"
#include "mixbalance_run.h"
#include "sonora/analyze/mix_balance_report.h"

using namespace sonora::analyze;
using namespace sonora::analyze::test;
namespace mb = sonora::analyze::mixbalance;

namespace {

MixFeatures features_of_tracks(const std::vector<MixTrackInput>& t, bool* ok = nullptr) {
    std::vector<MonoBuffer> audio;
    for (const auto& x : t) audio.push_back(x.audio);
    MixFeatures f;
    std::string err;
    mb::NativeMixFeatureExtractor ex;
    const bool good = ex.extract(t, audio, sum_tracks(t), f, err);
    if (ok) *ok = good;
    check(good, "features: " + err);
    return f;
}

MixTrackInput one(const char* id, MonoBuffer b) { return MixTrackInput{id, std::move(b)}; }

// ---- the figures ---------------------------------------------------------

void test_band_shares() {
    // Flat density over 150-400 and 1000-2500 Hz: the bands hold 250 and 1500 bins' worth.
    const auto f = features_of_tracks({one("x", part_noise({{150, 400}, {1000, 2500}}, 0.1, 10.0, 5))});
    check(f.bus_spectrum.valid, "spectrum valid");
    const double got = f.bus_spectrum.db[2] - f.bus_spectrum.db[4];
    check(std::fabs(got - 10.0 * std::log10(250.0 / 1500.0)) <= 0.5, "band shares follow the bins: " + std::to_string(got));
    check(f.bus_spectrum.db[0] <= -60.0 && f.bus_spectrum.db[7] <= -60.0, "an empty band is floored near -80 dB, not reported as level");
    double energy = 0.0;
    for (double d : f.bus_spectrum.db) energy += std::pow(10.0, d / 10.0);
    check(std::fabs(10.0 * std::log10(energy)) <= 0.2, "the bands sum to the broadband level (0 dB)");
}

void test_dynamics_swing() {
    const MonoBuffer steady = part_noise({{1100, 2400}}, 0.1, 10.0, 6);
    MonoBuffer swung = steady;
    modulate(swung, 6.0, 1.0);
    const auto a = features_of_tracks({one("x", steady)});
    const auto b = features_of_tracks({one("x", swung)});
    check(a.bus_dynamics.valid && b.bus_dynamics.valid, "dynamics valid");
    check(a.bus_dynamics.db[4] <= 2.0, "steady noise has a small range: " + std::to_string(a.bus_dynamics.db[4]));
    check(std::fabs(b.bus_dynamics.db[4] - 6.0) <= 2.0, "a 6 dB swing reads about 6 dB: " + std::to_string(b.bus_dynamics.db[4]));
}

void test_crest_and_loudness() {
    MonoBuffer sine;
    sine.sample_rate = kSynthRate;
    sine.samples.resize(static_cast<std::size_t>(5 * kSynthRate));
    for (std::size_t i = 0; i < sine.samples.size(); ++i)
        sine.samples[i] = static_cast<float>(0.1 * std::sin(2.0 * 3.14159265358979 * 1000.0 * double(i) / kSynthRate));
    MixFeatures f;
    mb::Spectrogram spec;
    std::string err;
    check(mb::extract_bus_features(sine, f, spec, err), "sine measurable: " + err);
    check(f.crest_valid && std::fabs(f.crest_db - 3.0103) <= 0.1, "a sine's crest is 3 dB: " + std::to_string(f.crest_db));
    // BS.1770: the K-weighting is +0.691 dB at 1 kHz, which the -0.691 offset of
    // the loudness definition cancels, so the figure is the mean square in dB.
    check(std::fabs(f.integrated_lufs - 10.0 * std::log10(0.005)) <= 0.3, "loudness: " + std::to_string(f.integrated_lufs));
}

void test_masking_cells() {
    // A partial each of two tracks in ERB bands 4, 5 and 6 (163-312 Hz), the
    // second 3 dB under: a steady gap of 3 dB, 3 dB inside the 6 dB window.
    const MonoBuffer loud = sine_comb({175, 225, 275}, 0.10, 10.0, 7);
    const MonoBuffer under = sine_comb({190, 240, 295}, 0.10 * std::pow(10.0, -3.0 / 20.0), 10.0, 8);
    const auto f = features_of_tracks({one("a", loud), one("b", under)});
    int cells = 0;
    bool right = true;
    for (const auto& c : f.masking) {
        if (c.band < 4 || c.band > 6) continue;  // the Hann skirts of a partial reach its neighbours at low level
        ++cells;
        right = right && c.masker == "a" && c.maskee == "b" && c.contested_fraction >= 0.95 && std::fabs(c.contested_db - 3.0) <= 0.5;
    }
    check(cells == 3, "two tracks 3 dB apart contest the three ERB bands they share: " + std::to_string(cells));
    check(right, "the louder masks, 3 dB inside the window, in every frame");
    const MaskingCell* w = worst_masking(f, "b");
    bool a_masked = false;
    for (const auto& c : f.masking) a_masked = a_masked || (c.maskee == "a" && c.band >= 4 && c.band <= 6);
    check(w && !a_masked, "worst_masking finds the maskee, and the louder track is not masked in the shared bands");

    const auto far = features_of_tracks({one("a", loud), one("b", sine_comb({190, 240, 295}, 0.01, 10.0, 8))});
    bool far_cell = false;
    for (const auto& c : far.masking) far_cell = far_cell || (c.band >= 4 && c.band <= 6);
    check(!far_cell, "20 dB apart is not contested in the shared bands");
    const auto apart = features_of_tracks({one("a", part_noise({{100, 200}}, 0.1, 10.0, 7)), one("b", part_noise({{2000, 3000}}, 0.1, 10.0, 8))});
    check(apart.masking.empty(), "disjoint ranges are not contested");
}

void test_refusals_and_invalid() {
    bool ok = true;
    MonoBuffer silent;
    silent.sample_rate = kSynthRate;
    silent.samples.assign(static_cast<std::size_t>(5 * kSynthRate), 0.0f);
    MixFeatures f;
    mb::Spectrogram spec;
    std::string err;
    check(!mb::extract_bus_features(silent, f, spec, err) && err.find("silent") != std::string::npos, "a silent mix is refused: " + err);
    std::vector<MixTrackInput> t = {one("a", part_noise({{150, 400}}, 0.1, 6.0, 1)), one("quiet", silent)};
    t[1].audio.samples.resize(t[0].audio.samples.size());
    const auto g = features_of_tracks(t, &ok);
    check(ok && g.find_track("quiet") && !g.find_track("quiet")->spectrum.valid && !g.find_track("quiet")->dynamics.valid,
          "a silent track keeps invalid sets, never zeros");
    mb::NativeMixFeatureExtractor ex;
    MixFeatures h;
    check(!ex.extract(t, {t[0].audio}, sum_tracks(t), h, err), "tracks and inputs of different count are refused");
    MonoBuffer nan = t[0].audio;
    nan.samples[10] = std::nanf("");
    check(!mb::extract_bus_features(nan, f, spec, err), "a non-finite sample is refused");
    check(!mb::compute_spectrogram(t[0].audio.samples, 8000.0, spec), "a rate too low for the bands is refused");
    MixFeatures round;
    check(parse_mix_features(mix_features_json(g), round, err), "extracted features pass the strict parser: " + err);
}

// ---- the surrogate -------------------------------------------------------

void test_eq_model_matches_native_eq() {
    mb::EqSettings e;
    e.n_bells = 1;
    e.bells[0] = {1000.0, -5.0, 2.0};
    e.low_shelf = true;
    e.low_freq = 150.0;
    e.low_gain_db = 3.0;
    e.high_shelf = true;
    e.high_freq = 4000.0;
    e.high_gain_db = -3.0;
    e.hpf = true;
    e.hpf_freq = 60.0;
    const MonoBuffer in = part_noise({{40, 16000}}, 0.1, 10.0, 9, 3.0);
    ChainProposal chain;
    chain.steps.push_back(mb::eq_step(e));
    tonematch::NativeChainRenderer renderer;
    MonoBuffer out;
    std::string err;
    check(renderer.render(chain, in, out, err), "the native eq renders the step: " + err);
    mb::Spectrogram a, b;
    mb::compute_spectrogram(in.samples, in.sample_rate, a);
    mb::compute_spectrogram(out.samples, out.sample_rate, b);
    std::vector<double> ma(kMaskingBands, 0.0), mo(kMaskingBands, 0.0);
    for (std::size_t t = 0; t < a.frames; ++t)
        for (int k = 0; k < kMaskingBands; ++k) {
            ma[std::size_t(k)] += a.erb[t * kMaskingBands + std::size_t(k)];
            mo[std::size_t(k)] += b.erb[t * kMaskingBands + std::size_t(k)];
        }
    double worst = 0.0;
    int judged = 0;
    for (int k = 0; k < kMaskingBands; ++k) {
        const double hz = mb::erb_band_centre_hz(k);
        if (hz < 100.0 || hz > 6000.0) continue;  // the zero-latency eq departs from the prototype near Nyquist
        const double real = mb::db10(mo[std::size_t(k)] / ma[std::size_t(k)]);
        worst = std::max(worst, std::fabs(real - mb::eq_response_db(e, hz)));
        ++judged;
    }
    std::printf("eq model vs native eq: worst %.2f dB over %d ERB bands\n", worst, judged);
    check(judged >= 20 && worst <= 1.0, "the closed-form eq follows the native eq within 1 dB: " + std::to_string(worst));
}

void test_compressor_curve() {
    mb::BandComp c{-20.0, 2.0};
    check(mb::comp_gain_reduction_db(-40.0, c) == 0.0, "no reduction well below the knee");
    check(std::fabs(mb::comp_gain_reduction_db(-10.0, c) - 5.0) <= 1e-9, "above the knee: (1 - 1/R) x over");
    // At the threshold the soft knee (6 dB) gives (1 - 1/R) (W/2)^2 / (2W) = 0.375 dB.
    check(std::fabs(mb::comp_gain_reduction_db(-20.0, c) - 0.375) <= 1e-9, "in the knee");
    double prev = 0.0;
    bool monotone = true;
    for (double l = -50.0; l <= 0.0; l += 0.5) {
        const double g = mb::comp_gain_reduction_db(l, c);
        monotone = monotone && g >= prev - 1e-12;
        prev = g;
    }
    check(monotone, "the curve never falls with level");
    check(mb::comp_gain_reduction_db(0.0, mb::BandComp{-20.0, 1.0}) == 0.0, "ratio 1 is off");
}

void test_surrogate_matches_real_cut() {
    const auto tracks = standard_tracks({});
    mb::Spectrogram bus;
    mb::compute_spectrogram(sum_tracks(tracks).samples, kSynthRate, bus);
    mb::MixModel model;
    std::string err;
    check(model.build(tracks, bus, err), "model builds: " + err);
    mb::EqSettings cut;
    cut.n_bells = 1;
    cut.bells[0] = {300.0, -5.0, 1.0};
    std::vector<mb::ErbGains> gains(tracks.size());
    gains[1] = mb::eq_gain_at_erb_db(cut);  // the pad
    const mb::Prediction p = model.predict(model.base(gains), mb::ErbGains{}, nullptr);

    MixBalanceProposal prop;
    TrackChain tc;
    tc.track_id = "pad";
    tc.chain.steps.push_back(mb::eq_step(cut));
    prop.tracks.push_back(tc);
    tonematch::NativeChainRenderer strip;
    ChainMixRenderer renderer(strip);
    std::vector<MonoBuffer> t;
    MonoBuffer real_bus;
    check(renderer.render(prop, tracks, t, real_bus, err), "real render: " + err);
    MixFeatures real;
    mb::Spectrogram unused;
    check(mb::extract_bus_features(real_bus, real, unused, err), "real measure: " + err);
    double worst = 0.0;
    for (std::size_t b = 0; b < kMixBands; ++b) worst = std::max(worst, std::fabs(p.spectrum.db[b] - real.bus_spectrum.db[b]));
    std::printf("surrogate vs real bus after a pad cut: worst %.2f dB over 8 bands\n", worst);
    check(p.spectrum.valid && worst <= 1.0, "the surrogate's bus follows the real one within 1 dB: " + std::to_string(worst));
    const mb::Prediction base = model.baseline();
    const MixFeatures before = features_of_tracks(tracks);
    double zero = 0.0;
    for (std::size_t b = 0; b < kMixBands; ++b) zero = std::max(zero, std::fabs(base.spectrum.db[b] - before.bus_spectrum.db[b]) + std::fabs(base.dynamics.db[b] - before.bus_dynamics.db[b]));
    check(zero <= 0.05, "with nothing changed the model reads the real figures: " + std::to_string(zero));
}

// ---- targets -------------------------------------------------------------

void test_shipped_table_and_reference() {
    MixTargetTable table;
    std::string err;
    check(mb::load_mix_targets_file(MIXBALANCE_TARGETS, table, err), "the shipped table loads: " + err);
    check(table.provisional && table.sources.empty(), "the shipped table says it is provisional and holds no source");
    check(table.curves.size() == 8 && table.find(MixGenre::Flat), "eight curves, flat among them");
    for (const auto& c : table.curves) {
        double mean = 0.0;
        for (double d : c.spectrum_db) mean += std::pow(10.0, d / 10.0);
        check(std::fabs(10.0 * std::log10(mean)) <= 0.3, std::string(mix_genre_name(c.genre)) + ": band shares sum to the whole");
        check(c.spectrum_db[0] > c.spectrum_db[7], std::string(mix_genre_name(c.genre)) + ": a falling tilt");
    }
    MixTarget t;
    MixBandArray tilted = table.find(MixGenre::Speech)->spectrum_db;
    check(resolve_mix_target(table, MixGenre::Auto, tilted, t, err) && t.curve.genre == MixGenre::Speech && t.provisional,
          "auto picks the nearest curve and carries the provisional label");
    MixTargetTable none;
    check(!mb::load_mix_targets_file("/nonexistent/mix_targets.json", none, err) && err.find("cannot open") != std::string::npos,
          "a table that is not there fails loudly");
    MixTarget ref;
    check(mb::reference_target(sum_tracks(standard_tracks({})), "ref.wav", ref, err) && ref.reference && !ref.provisional, "a reference becomes a target: " + err);
    MonoBuffer shortref = part_noise({{100, 5000}}, 0.1, 1.0, 3);
    check(!mb::reference_target(shortref, "short.wav", ref, err) && err.find("too short") != std::string::npos, "a reference too short to measure is refused: " + err);
}

// ---- golden --------------------------------------------------------------

struct GoldenCase {
    const char* name;
    std::vector<MixTrackInput> tracks;
};

std::vector<GoldenCase> golden_cases() {
    Sources swung;
    swung.lead_lo = 1100;
    swung.lead_hi = 2400;
    swung.lead_depth_db = 6.0;
    return {{"pink_wide", {one("x", part_noise({{40, 16000}}, 0.1, 10.0, 21, 3.0))}},
            {"standard_mix", standard_tracks({})},
            {"swung_lead", standard_tracks(swung)},
            {"contest", {one("a", part_noise({{150, 400}}, 0.10, 10.0, 7)), one("b", part_noise({{150, 400}}, 0.07, 10.0, 8))}}};
}

std::string read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

bool near_sets(const MixBandSet& a, const MixBandSet& b, double tol) {
    if (a.valid != b.valid) return false;
    for (std::size_t i = 0; i < kMixBands; ++i)
        if (std::fabs(a.db[i] - b.db[i]) > tol) return false;
    return true;
}

void test_golden(const std::string& dir, bool write) {
    for (const GoldenCase& c : golden_cases()) {
        const MixFeatures got = features_of_tracks(c.tracks);
        const std::string path = dir + "/" + c.name + ".json";
        std::string text, err;
        if (write) {
            sonora::json::write(mix_features_json(got), text, err);
            std::ofstream(path, std::ios::binary | std::ios::trunc) << text << "\n";
            continue;
        }
        sonora::json::Value root;
        MixFeatures want;
        check(tonematch_json::parse_root(read_file(path), root, "golden", err) && parse_mix_features(root, want, err),
              std::string("golden parses: ") + path + ": " + err);
        check(near_sets(got.bus_spectrum, want.bus_spectrum, 0.1), std::string("golden spectrum: ") + c.name);
        check(near_sets(got.bus_dynamics, want.bus_dynamics, 0.2), std::string("golden dynamics: ") + c.name);
        check(near_sets(got.bus_band_crest, want.bus_band_crest, 0.2), std::string("golden band crest: ") + c.name);
        check(std::fabs(got.crest_db - want.crest_db) <= 0.1 && std::fabs(got.integrated_lufs - want.integrated_lufs) <= 0.1,
              std::string("golden crest and loudness: ") + c.name);
        check(got.masking.size() == want.masking.size(), std::string("golden masking cell count: ") + c.name);
        for (std::size_t i = 0; i < got.masking.size() && i < want.masking.size(); ++i)
            check(got.masking[i].masker == want.masking[i].masker && got.masking[i].band == want.masking[i].band &&
                      std::fabs(got.masking[i].contested_db - want.masking[i].contested_db) <= 0.2,
                  std::string("golden masking cell: ") + c.name);
    }
}

}  // namespace

int main(int argc, char** argv) {
    std::string golden = MIXBALANCE_GOLDEN_DIR;
    bool write = false;
    for (int i = 1; i + 1 < argc; ++i)
        if (!std::strcmp(argv[i], "--write-golden")) golden = argv[i + 1], write = true;
    test_band_shares();
    test_dynamics_swing();
    test_crest_and_loudness();
    test_masking_cells();
    test_refusals_and_invalid();
    test_eq_model_matches_native_eq();
    test_compressor_curve();
    test_surrogate_matches_real_cut();
    test_shipped_table_and_reference();
    test_golden(golden, write);
    if (failures() == 0) std::puts("test_analyze_mixbalance_measure: ok");
    return failures() == 0 ? 0 : 1;
}
