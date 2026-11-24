// SPDX-License-Identifier: GPL-3.0-or-later
//
// The parts of the neural Tone Match fit that need no trainer (ADR-0324 §1,
// §2, §4): the tiers and their gates, a `.nam` through the shipped kernels
// and the held-out error, case detection, wet/dry alignment, the trainer's
// result file and the model in the session. Synthetic audio only; the
// networks are the repository's own test networks.
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "fit_files.h"
#include "model_run.h"
#include "reference_prep.h"
#include "session_assets.h"
#include "sonora/sha256.h"
#include "tiers.h"
#include "tonematch_synth.h"

using namespace sonora::analyze;
using namespace sonora::analyze::neural;
using namespace sonora::analyze::test;
namespace ntm = sonora::tonematch;
namespace fs = std::filesystem;

namespace {

// A feature set with every value valid: spectrum ramp, MFCC, harmonics.
FeatureSet filled_set() {
    FeatureSet s = make_feature_set(guitar_profile().families);
    for (auto& f : s.families)
        for (auto& v : f.values) {
            v.valid = true;
            for (std::size_t i = 0; i < v.values.size(); ++i) v.values[i] = 10.0 + double(i % 7);
        }
    return s;
}

void set_value(FeatureSet& s, const char* family, const char* id, double v, std::size_t i = 0) {
    for (auto& f : s.families)
        if (f.family == family)
            for (auto& x : f.values)
                if (x.id == id) x.values[i] = v;
}

void invalidate(FeatureSet& s, const char* family, const char* id) {
    for (auto& f : s.families)
        if (f.family == family)
            for (auto& x : f.values)
                if (x.id == id) x.valid = false;
}

// Alternating +-d on the spectrum: an RMS (mean-removed) distance of d.
void wobble_spectrum(FeatureSet& s, double d) {
    for (auto& f : s.families)
        if (f.family == "spectrum")
            for (std::size_t i = 0; i < f.values[0].values.size(); ++i) f.values[0].values[i] += (i % 2 ? d : -d);
}

TierResult tier_of(ntm::Mode mode, const FeatureSet& ref, const FeatureSet& ours, bool esr = false, double e = 0.0) {
    TierRequest r;
    r.mode = mode;
    r.reference = &ref;
    r.ours = &ours;
    r.has_esr = esr;
    r.esr = e;
    return evaluate_tiers(r, guitar_profile());
}

const FeatureRow* row(const TierResult& t, const char* name) {
    for (const auto& r : t.rows)
        if (r.name == name) return &r;
    return nullptr;
}

void test_tiers() {
    const FeatureSet ref = filled_set();
    FeatureSet same = ref;
    check(tier_of(ntm::Mode::Capture, ref, same, true, 0.001).tier == ntm::Tier::Exact, "identical + tiny ESR: Exact capture");
    check(tier_of(ntm::Mode::Isolated, ref, same).tier == ntm::Tier::Matched, "identical stem: Matched, the ceiling of its case");
    check(tier_of(ntm::Mode::Mix, ref, same).tier == ntm::Tier::Approximate, "identical mix: Approximate, never more");
    check(tier_of(ntm::Mode::Capture, ref, same).tier == ntm::Tier::Matched,
          "a result with no held-out pair (the chain) is never sample-exact");

    const TierResult bad_esr = tier_of(ntm::Mode::Capture, ref, same, true, 0.03);
    check(bad_esr.tier == ntm::Tier::Matched && row(bad_esr, "esr") && !row(bad_esr, "esr")->passed &&
              row(bad_esr, "esr")->reason.find("beyond what the model reached") != std::string::npos,
          "ESR 0.03 misses the Exact gate: one step down, with its reason");

    // The spectrum gates: Exact 0.5, Matched 1.0, Approximate 1.5 dB.
    FeatureSet s = ref;
    wobble_spectrum(s, 0.8);
    const TierResult t08 = tier_of(ntm::Mode::Capture, ref, s, true, 0.001);
    check(t08.tier == ntm::Tier::Matched, "0.8 dB spectrum: Matched, not Exact");
    check(row(t08, "spectrum") && !row(t08, "spectrum")->passed && row(t08, "spectrum")->gate == 0.5f &&
              row(t08, "spectrum")->reason.rfind("Spectrum: residual 0.8 dB", 0) == 0,
          "the row names the gate of the case's ceiling and the figure: " + (row(t08, "spectrum") ? row(t08, "spectrum")->reason : ""));
    s = ref;
    wobble_spectrum(s, 1.2);
    check(tier_of(ntm::Mode::Isolated, ref, s).tier == ntm::Tier::Approximate, "1.2 dB spectrum on a stem: Approximate");
    check(tier_of(ntm::Mode::Isolated, ref, s).rows.front().gate == 1.0f, "a stem's rows carry the Matched gate");
    s = ref;
    wobble_spectrum(s, 1.7);
    check(tier_of(ntm::Mode::Mix, ref, s).tier == ntm::Tier::NotReached, "1.7 dB spectrum: beyond Approximate, Not reached");

    // Decay is a ratio shown in percent: 15 % Matched, 20 % Approximate.
    FeatureSet a = ref, b = ref;
    set_value(a, "dynamics", "decay_ms", 100.0);
    set_value(b, "dynamics", "decay_ms", 112.0);
    check(tier_of(ntm::Mode::Isolated, a, b).tier == ntm::Tier::Matched, "decay 12 %: Matched");
    set_value(b, "dynamics", "decay_ms", 118.0);
    const TierResult t18 = tier_of(ntm::Mode::Isolated, a, b);
    check(t18.tier == ntm::Tier::Approximate && row(t18, "decay") && row(t18, "decay")->unit == "%" &&
              std::fabs(row(t18, "decay")->residual - 18.0f) < 0.01f,
          "decay 18 %: Approximate, shown in percent");

    // A harmonic level out by 2.6 dB: the plan's own example sentence.
    b = ref;
    set_value(b, "harmonics", "levels_db", ref.find("harmonics", "levels_db")->values[2] + 2.6, 2);
    const TierResult th = tier_of(ntm::Mode::Isolated, ref, b);
    check(row(th, "harmonics_h2_h7") && row(th, "harmonics_h2_h7")->reason ==
                                           "Distortion: residual 2.6 dB - beyond what the model reached",
          "distortion reason is worded as the window shows it: " + (row(th, "harmonics_h2_h7") ? row(th, "harmonics_h2_h7")->reason : ""));

    // A measure that cannot be taken blocks more than Approximate, said so.
    b = ref;
    invalidate(b, "harmonics", "slope_db_per_10db");
    const TierResult tu = tier_of(ntm::Mode::Isolated, ref, b);
    check(tu.tier == ntm::Tier::Approximate && row(tu, "distortion_slope") &&
              row(tu, "distortion_slope")->reason.find("not measurable") != std::string::npos,
          "an unmeasurable row caps the tier at Approximate");
    FeatureSet none = make_feature_set(guitar_profile().families);
    check(tier_of(ntm::Mode::Isolated, ref, none).tier == ntm::Tier::NotReached, "nothing measurable: Not reached");

    check(normalised_score(guitar_profile(), {}) == kScoreWorst, "no residual: the worst score, finite");
    std::vector<FeatureResidual> at_tol;
    for (const auto& t : guitar_profile().tolerances) at_tol.push_back({t.family, t.value, t.tolerance, t.tolerance, Verdict::Green, ""});
    check(std::fabs(normalised_score(guitar_profile(), at_tol) - 1.0) < 1e-9, "everything at its tolerance scores 1.0");
    at_tol[0].distance = std::nan("");
    check(normalised_score(guitar_profile(), at_tol) == kScoreWorst, "a non-finite distance scores the worst, finite");
}

bool load_net(const char* file, sonora::ampcab::NamModel& m) {
    std::string bytes, err;
    if (!read_file(std::string(TMN_NETS_DIR) + "/" + file, bytes)) return false;
    const bool ok = sonora::ampcab::parse_nam(bytes, &m, &err);
    if (!ok) std::fprintf(stderr, "%s: %s\n", file, err.c_str());
    return ok;
}

void test_model_run() {
    sonora::ampcab::NamModel feather, lstm;
    check(load_net("feather.nam", feather) && load_net("lstm_1x16.nam", lstm), "the test networks load");
    const MonoBuffer di = synth_di(3.0);
    for (const auto* m : {&feather, &lstm}) {
        MonoBuffer out, again;
        std::string err;
        check(run_nam(*m, di, out, err) && run_nam(*m, di, again, err), "run: " + err);
        check(out.samples.size() == di.samples.size(), "the output lines up with the input");
        bool finite = true;
        for (float v : out.samples) finite = finite && std::isfinite(v);
        check(finite && out.samples == again.samples, "finite and deterministic");
        check(rms_of(out.samples) > 1e-6, "the network plays something");
    }
    // A DI at another rate is resampled to the capture's and back.
    MonoBuffer di44 = di, out44;
    di44.sample_rate = 44100.0;
    di44.samples.resize(static_cast<std::size_t>(2.0 * 44100.0));
    std::string err;
    check(run_nam(feather, di44, out44, err) && out44.samples.size() == di44.samples.size() && out44.sample_rate == 44100.0,
          "44.1 kHz in, 44.1 kHz out, same length");
    MonoBuffer bad = di;
    bad.samples[10] = std::nanf("");
    check(!run_nam(feather, bad, out44, err), "a non-finite sample is refused, not played");

    std::vector<float> x = di.samples, nx = di.samples, noise(x.size());
    for (float& v : nx) v = -0.5f * v;
    Rng rng(3);
    for (float& v : noise) v = static_cast<float>(rng.uniform());
    check(gain_matched_esr(x, x) < 1e-9, "ESR of a signal against itself is 0");
    check(gain_matched_esr(x, nx) < 1e-6, "level and polarity do not count: the best gain is taken");
    check(gain_matched_esr(x, noise) > 0.9, "unrelated signals score near 1");
    check(gain_matched_esr(std::vector<float>(100, 0.0f), x) == 1.0, "silence scores 1");
}

void test_classify() {
    const MonoBuffer stem = synth_di(10.0);
    MonoBuffer mix = mix_at(stem, synth_band(10.0), 0.0);
    Dominance ds, dm;
    std::string err;
    check(measure_dominance(stem, ds, err) && measure_dominance(mix, dm, err), "dominance: " + err);
    std::printf("  stem: sustained %.3f, low band %.4f; mix: sustained %.3f, low band %.4f\n", ds.harmonic_ratio,
                ds.low_band_ratio, dm.harmonic_ratio, dm.low_band_ratio);
    check(classify(ds) == ntm::Mode::Isolated, "a guitar-only stem is Isolated");
    check(classify(dm) == ntm::Mode::Mix, "a stem under drums and bass is a Mix");
    MonoBuffer empty;
    check(!measure_dominance(empty, ds, err), "an empty region is refused");
}

// An amp-like truth chain: a tanh drive into a 5 kHz one-pole, short in
// time like a real amp and cabinet. The repository's test networks are
// random weights over a 4000-sample receptive field: their output's
// envelope sits some 500 samples from its input's (and the LSTM's is not
// the input's at all), so no wet/dry alignment can, or should, find the
// nominal lag through them.
MonoBuffer amp_like(const MonoBuffer& in) {
    MonoBuffer out = in;
    const double a = 1.0 - std::exp(-2.0 * 3.14159265358979323846 * 5000.0 / in.sample_rate);
    double st = 0.0;
    for (float& v : out.samples) {
        st += a * (std::tanh(4.0 * double(v)) - st);
        v = static_cast<float>(st);
    }
    return out;
}

// A "performance": the DI, and what the truth chain made of it, the wet
// later by `delay` samples and optionally upside down.
void test_align() {
    const MonoBuffer dry = synth_di(14.0, 7, 1.3);
    const MonoBuffer y = amp_like(dry);
    std::string err;
    const std::size_t delay = 700, rate = 48000, region_from = rate, region_len = 10 * rate;
    for (float sign : {1.0f, -1.0f}) {
        std::vector<float> wet(region_len);
        for (std::size_t i = 0; i < region_len; ++i) wet[i] = sign * y.samples[region_from + i - delay];
        PairAlignment al;
        check(align_pair(wet, dry.samples, rate, al, err), "align: " + err);
        check(std::fabs(al.offset_ms - (-double(delay) / 48.0)) < 0.03,
              "the lag is found to the sample, polarity " + std::to_string(sign) + ": " + std::to_string(al.offset_ms) + " ms");
        check(al.confidence > 0.5 && al.length > 8 * rate, "a confident, long overlap");
        std::vector<float> w(wet.begin() + static_cast<std::ptrdiff_t>(al.wet_begin),
                             wet.begin() + static_cast<std::ptrdiff_t>(al.wet_begin + al.length));
        MonoBuffer d;
        d.samples.assign(dry.samples.begin() + static_cast<std::ptrdiff_t>(al.dry_begin),
                         dry.samples.begin() + static_cast<std::ptrdiff_t>(al.dry_begin + al.length));
        d.sample_rate = dry.sample_rate;
        const MonoBuffer dy = amp_like(d);
        check(gain_matched_esr(dy.samples, w) < 0.01, "the pair lines up: the model on the dry gives the wet");
    }
    std::vector<float> noise(region_len);
    Rng rng(5);
    for (float& v : noise) v = static_cast<float>(rng.uniform());
    PairAlignment al;
    check(!align_pair(noise, dry.samples, rate, al, err) && err.find("do not look like one performance") != std::string::npos,
          "files that are not one performance are refused: " + err);
}

void test_trainer_result(const std::string& dir) {
    const fs::path out = fs::path(dir) / "tr";
    fs::create_directories(out);
    TrainerResult r;
    bool absent = false;
    std::string err;
    check(read_trainer_result(out.string(), r, absent, err) && absent, "no result file: absent, not an error");
    auto write = [&](const std::string& text) { std::ofstream(out / "result.json", std::ios::trunc) << text; };
    const std::string good =
        R"({"schema":"sonora.tonematch.result/1","stop":"good_enough","model":"model.nam","architecture":"wavenet_feather",)"
        R"("base_model_id":"base-a","weights_use":"distributable","training":{"pipeline":"training/tonematch"}})";
    write(good);
    check(!read_trainer_result(out.string(), r, absent, err) && err.find("model.nam is not there") != std::string::npos,
          "a result naming a model that is not there is refused: " + err);
    std::ofstream(out / "model.nam") << "x";
    check(read_trainer_result(out.string(), r, absent, err) && !absent && r.stop == FitStop::GoodEnough &&
              r.base_model_id == "base-a" && r.eco_path.empty(),
          "a good result: " + err);
    write(std::string(good).replace(good.find("model.nam"), 9, "../x.nam"));
    check(!read_trainer_result(out.string(), r, absent, err) && err.find("not a file name inside") != std::string::npos,
          "a path out of the folder is refused: " + err);
    write(std::string(good).replace(good.find("result/1"), 8, "result/9"));
    check(!read_trainer_result(out.string(), r, absent, err), "a wrong schema is refused");
    write(std::string(good).replace(good.find("good_enough"), 11, "perfect"));
    check(!read_trainer_result(out.string(), r, absent, err), "an unknown stop is refused");
    write("{");
    check(!read_trainer_result(out.string(), r, absent, err), "malformed JSON is refused");
}

void test_assets(const std::string& dir) {
    const fs::path session = fs::path(dir) / "session";
    ModelFiles files;
    check(read_file(std::string(TMN_NETS_DIR) + "/feather.nam", files.model_bytes) &&
              read_file(std::string(TMN_NETS_DIR) + "/lstm_1x16.nam", files.eco_bytes),
          "read the networks");
    const ntm::ToneModelAsset a = asset_for(files);
    check(a.sha256 == sonora::sha256_hex(files.model_bytes) && a.relative_path == "assets/tonematch/" + a.sha256 + ".nam" &&
              ntm::validate_asset(a).empty() && !a.eco_sha256.empty(),
          "the asset record is the content address");
    std::string err;
    check(!store_assets(session.string(), a, files, "{}", err) && err.find("session folder does not exist") != std::string::npos,
          "no session folder: refused, nothing created");
    check(!fs::exists(session), "and the folder is not made for it");
    fs::create_directories(session);

    ntm::TonematchBlock b;
    b.mode = ntm::Mode::Isolated;
    b.reference_sha256 = std::string(64, 'a');
    b.di_take_id = "take-1";
    b.region_start_s = 1.0f;
    b.region_end_s = 11.0f;
    b.base_model_id = "base-a";
    b.baseline_score = 0.4f;
    b.scores = {{"spectrum", 0.3f}};
    b.tier = ntm::Tier::Matched;
    const std::string card = card_text(a, sonora::json::Value::object(), b, err);
    check(!card.empty(), "card: " + err);
    sonora::json::Value root;
    sonora::json::Error perr;
    check(sonora::json::parse(card, root, perr) && root.find("tonematch") && root.find("training") &&
              root.find("name")->text().find("Tone Match model") == 0,
          "the card holds the tonematch and training blocks");
    ntm::TonematchBlock back;
    check(ntm::read_tonematch(*root.find("tonematch"), back).empty() && back == b, "the tonematch block round trips");
    check(card_text(a, sonora::json::Value::string("no"), b, err).empty(), "a training block that is not an object is refused");

    check(store_assets(session.string(), a, files, card, err), "store: " + err);
    std::string held;
    check(read_file((session / a.relative_path).string(), held) && held == files.model_bytes &&
              fs::exists(session / a.eco_relative_path) && fs::exists(session / ntm::card_relative_path(a.sha256)),
          "model, eco and card are in the session under their hashes");
    int files_seen = 0;
    for (const auto& e : fs::directory_iterator(session / "assets/tonematch")) {
        ++files_seen;
        check(e.path().filename().string()[0] != '.', "no hidden temp left: " + e.path().string());
    }
    check(files_seen == 3, "exactly three files");
    check(store_assets(session.string(), a, files, card, err), "storing the same model again is a no-op: " + err);
    std::ofstream(session / a.relative_path, std::ios::trunc) << "tampered";
    check(!store_assets(session.string(), a, files, card, err) && err.find("does not hold its own bytes") != std::string::npos,
          "a file of that name with other bytes is refused, never overwritten: " + err);
    check(read_file((session / a.relative_path).string(), held) && held == "tampered", "and left as it was");
}

}  // namespace

int main() {
    const std::string dir = scratch_dir("neural_prep");
    test_tiers();
    test_model_run();
    test_classify();
    test_align();
    test_trainer_result(dir);
    test_assets(dir);
    if (failures()) {
        std::fprintf(stderr, "%d check(s) failed\n", failures());
        return 1;
    }
    std::puts("tonematch neural prep: all checks passed");
    return 0;
}
