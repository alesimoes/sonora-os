// SPDX-License-Identifier: GPL-3.0-or-later
//
// The predictor runtime of the warm start (ADR-0310 §4) without ONNX Runtime:
// a scripted ModelRunner stands in for the graph, so what is tested is what
// the runtime adds around a model: layout, size and digest refusals, the
// output check, the 20 ms limit (a fake clock, no waiting), the seed and
// step scale it builds, the `--warm-start` flag, and the report field. The
// real ORT graph is test_predictor_ort_parity.cpp (built with ONNX Runtime).
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "predictor_fixture.h"
#include "param_predictor_ort.h"
#include "tonematch_pipeline.h"
#include "warm_start_cli.h"

using namespace sonora::analyze;
using namespace predictor_fixture;
namespace fs = std::filesystem;

namespace {

// Answers a fixed vector; counts the calls.
class ScriptedRunner final : public ModelRunner {
public:
    explicit ScriptedRunner(std::vector<float> answer) : answer_(std::move(answer)) {}
    bool run(const std::vector<Tensor>& inputs, std::vector<Tensor>& outputs, std::string&) override {
        ++runs;
        last_input = inputs.at(0);
        Tensor t;
        t.name = "y";
        t.shape = {1, static_cast<std::int64_t>(answer_.size())};
        t.data = answer_;
        outputs = {t};
        return true;
    }
    int runs = 0;
    Tensor last_input;

private:
    std::vector<float> answer_;
};

class ScriptedFactory final : public RunnerFactory {
public:
    explicit ScriptedFactory(std::vector<float> answer) : answer_(std::move(answer)) {}
    std::unique_ptr<ModelRunner> open(const ManifestEntry&, const std::string&, std::string&) override {
        ++opened;
        return std::make_unique<ScriptedRunner>(answer_);
    }
    int opened = 0;

private:
    std::vector<float> answer_;
};

// Each reading advances by `step_ms`: one query = one step.
OrtParamPredictor::ClockMs ticking(double step_ms) {
    auto now = std::make_shared<double>(0.0);
    return [now, step_ms] {
        *now += step_ms;
        return *now;
    };
}

std::vector<float> answer(const InstrumentProfile& p, float u, float log_sigma) {
    std::vector<float> y(p.params.size(), u);
    y.insert(y.end(), p.params.size(), log_sigma);
    return y;
}

OrtParamPredictor make(const std::vector<float>& y, OrtParamPredictor::ClockMs clock) {
    const InstrumentProfile profile = guitar_profile();
    return OrtParamPredictor(std::make_unique<ScriptedRunner>(y), "param_predictor_guitar/1", profile,
                             tonematch::guitar_seed_chain(profile), std::move(clock));
}

void test_prediction_builds_a_seed() {
    const InstrumentProfile profile = guitar_profile();
    OrtParamPredictor p = make(answer(profile, 0.5f, std::log(0.2f)), ticking(3.0));
    WarmStartOutcome o;
    const ChainProposal base = tonematch::guitar_seed_chain(profile);
    const auto w = resolve_warm_start(WarmStartMode::Auto, &p, profile, reference_features(), o, &base);
    check(w.has_value() && o.used, "a good answer is used: " + o.reason);
    if (!w) return;
    check(warm_start_line(o) == "warm_start: model param_predictor_guitar/1", "the model is named in the line");
    check(w->step_scale.size() == profile.params.size(), "one step per searchable parameter");
    for (double s : w->step_scale) check(std::fabs(s - 0.2) < 1e-6, "step scale is exp(log-sigma)");
    check(p.last_query_ms() == 3.0, "the query time is kept");
    double drive = -1.0, quality = -1.0;
    for (const auto& s : w->seed.steps)
        for (const auto& q : s.params) {
            if (s.plugin_id == "saturator" && q.id == "drive") drive = q.value;
            if (s.plugin_id == "saturator" && q.id == "quality") quality = q.value;
        }
    check(std::fabs(drive - 18.0) < 1e-6, "drive is the row's midpoint (0.5 of 0..36)");
    check(quality == tonematch::kSaturatorQuality, "a parameter the profile does not search keeps the seed's value");
    check(w->seed.steps.size() == base.steps.size(), "the chain keeps the static seed's shape");
}

void test_the_query_is_timed_and_limited() {
    const InstrumentProfile profile = guitar_profile();
    OrtParamPredictor slow = make(answer(profile, 0.5f, -1.0f), ticking(25.0));
    WarmStartOutcome o;
    const auto w = resolve_warm_start(WarmStartMode::Auto, &slow, profile, reference_features(), o);
    check(!w && !o.used, "over 20 ms is not used");
    check(warm_start_line(o) == "warm_start: none (too slow (25.0 ms, limit 20.0 ms))", "the line says too slow: " + warm_start_line(o));
    check(slow.last_query_ms() == 25.0, "and the figure is still reported");
}

void test_bad_answers_are_refused() {
    const InstrumentProfile profile = guitar_profile();
    WarmStartOutcome o;
    OrtParamPredictor shortish = make(std::vector<float>(3, 0.5f), ticking(1.0));
    check(!resolve_warm_start(WarmStartMode::Auto, &shortish, profile, reference_features(), o) &&
              o.reason.find("model output is not") == 0,
          "a short output is refused: " + o.reason);
    std::vector<float> nan = answer(profile, 0.5f, -1.0f);
    nan[2] = std::nanf("");
    OrtParamPredictor bad = make(nan, ticking(1.0));
    check(!resolve_warm_start(WarmStartMode::Auto, &bad, profile, reference_features(), o) &&
              o.reason == "model output is not finite",
          "a NaN output is refused: " + o.reason);
    OrtParamPredictor wide = make(answer(profile, 0.5f, 0.7f), ticking(1.0));
    check(!resolve_warm_start(WarmStartMode::Auto, &wide, profile, reference_features(), o) &&
              o.reason == "invalid prediction: step_scale outside (0, 1]",
          "a step above 1 is not clamped, it is refused: " + o.reason);
}

void test_the_input_is_the_feature_vector() {
    const InstrumentProfile profile = guitar_profile();
    auto runner = std::make_unique<ScriptedRunner>(answer(profile, 0.5f, -1.0f));
    ScriptedRunner* raw = runner.get();
    OrtParamPredictor p(std::move(runner), "m/1", profile, tonematch::guitar_seed_chain(profile), ticking(1.0));
    WarmStart w;
    std::string error;
    PredictorInput in;
    in.reference = reference_features();
    check(p.predict(in, w, error), "predict: " + error);
    const auto v = feature_vector(in.reference);
    check(raw->last_input.shape == std::vector<std::int64_t>({1, std::int64_t(v.size())}), "input is [1, N]");
    check(raw->last_input.data.size() == v.size() && raw->last_input.data[3] == float(v[3]), "in schema order");
    check(raw->runs == 2, "one warm-up run, one timed run");
}

void test_the_loader_refuses() {
    const fs::path dir = fs::temp_directory_path() / ("sonora_predictor_ort_" + std::to_string(std::rand()));
    const InstrumentProfile profile = guitar_profile();
    const ChainProposal base = tonematch::guitar_seed_chain(profile);
    ScriptedFactory factory(answer(profile, 0.5f, -1.0f));
    std::string error;
    const ModelPolicy policy;

    const std::string bytes = "not really a graph, the runner is scripted";
    auto load = [&](const std::string& manifest_path, const std::string& name) {
        Manifest m;
        std::string e;
        check(load_manifest_file(manifest_path, m, e), "manifest: " + e);
        error.clear();
        return load_param_predictor(m, name, dir.string(), policy, factory, profile, base, error);
    };

    const std::string good = write_model(dir, "param_predictor_guitar", "g.onnx", bytes);
    check(load(good, "param_predictor_guitar") != nullptr, "a manifest model of the right layout loads: " + error);
    check(load(good, "param_predictor_drums") == nullptr && error == "no model", "an unlisted model is 'no model'");

    const std::string wrong = write_model(dir, "param_predictor_guitar", "g2.onnx", bytes, "waveform_stems_v1");
    check(load(wrong, "param_predictor_guitar") == nullptr && error.find("is not param_mlp_v1") != std::string::npos,
          "another layout is refused: " + error);

    const std::string big = write_model(dir, "param_predictor_guitar", "big.onnx", std::string(1500001, 'x'));
    const int opened = factory.opened;
    check(load(big, "param_predictor_guitar") == nullptr && error.find("over the 1.5 MB limit") != std::string::npos,
          "a model over 1.5 MB is refused: " + error);
    check(factory.opened == opened, "and never opened");

    // The file changed after the manifest was written.
    write_model(dir, "param_predictor_guitar", "g3.onnx", bytes);
    std::ofstream(dir / "g3.onnx", std::ios::binary) << "short";
    check(load((dir / "param_predictor_guitar.manifest.json").string(), "param_predictor_guitar") == nullptr &&
              error.find("size") != std::string::npos,
          "a changed file is refused: " + error);
    std::ofstream(dir / "g3.onnx", std::ios::binary) << std::string(bytes.size(), 'y');
    check(load((dir / "param_predictor_guitar.manifest.json").string(), "param_predictor_guitar") == nullptr &&
              error.find("sha256 mismatch") != std::string::npos,
          "a wrong digest is refused: " + error);
    fs::remove_all(dir);
}

void test_the_flag_and_the_factory() {
    WarmStartChoice c;
    check(parse_warm_start_arg("off", c) && c.mode == WarmStartMode::Off, "off");
    check(parse_warm_start_arg("auto", c) && c.mode == WarmStartMode::Auto && c.model.empty(), "auto");
    check(parse_warm_start_arg("param_predictor_drums", c) && c.model == "param_predictor_drums", "a model name");
    check(!parse_warm_start_arg("Bad Name", c) && !parse_warm_start_arg("../x", c) && !parse_warm_start_arg("", c),
          "anything else is refused");

    const fs::path dir = fs::temp_directory_path() / ("sonora_predictor_flag_" + std::to_string(std::rand()));
    const InstrumentProfile profile = guitar_profile();
    const ChainProposal base = tonematch::guitar_seed_chain(profile);
    ScriptedFactory factory(answer(profile, 0.5f, -1.0f));
    ManifestArgs paths;
    paths.manifest = write_model(dir, "param_predictor_guitar", "g.onnx", "scripted");
    paths.models_dir = dir.string();
    WarmStartOutcome o;

    check(make_warm_start_predictor({WarmStartMode::Off, ""}, profile, base, paths, factory) == nullptr &&
              factory.opened == 0,
          "off builds nothing and opens no model");
    auto auto_p = make_warm_start_predictor({WarmStartMode::Auto, ""}, profile, base, paths, factory);
    check(auto_p && resolve_warm_start(WarmStartMode::Auto, auto_p.get(), profile, reference_features(), o).has_value(),
          "auto finds the head's own entry: " + o.reason);

    InstrumentProfile kick = profile;
    kick.cls = InstrumentClass::Kick;
    auto drums = make_warm_start_predictor({WarmStartMode::Auto, ""}, kick, base, paths, factory);
    check(drums && !resolve_warm_start(WarmStartMode::Auto, drums.get(), kick, reference_features(), o) && o.reason == "no model",
          "no entry for the head: 'no model': " + o.reason);
    auto named = make_warm_start_predictor({WarmStartMode::Auto, "nothing"}, profile, base, paths, factory);
    check(named && !resolve_warm_start(WarmStartMode::Auto, named.get(), profile, reference_features(), o) &&
              o.reason == "model 'nothing' is not in the manifest",
          "a named model that is not there says so: " + o.reason);

    paths.manifest = (dir / "absent.json").string();
    auto lost = make_warm_start_predictor({WarmStartMode::Auto, ""}, profile, base, paths, factory);
    check(lost && !resolve_warm_start(WarmStartMode::Auto, lost.get(), profile, reference_features(), o) && !o.reason.empty(),
          "an unreadable manifest degrades, with a reason: " + o.reason);
    fs::remove_all(dir);
}

void test_the_report_field() {
    WarmStartReport used;
    used.outcome.used = true;
    used.outcome.model_id = "param_predictor_guitar/1";
    used.query_ms = 3.5;
    WarmStartReport none;
    none.outcome.reason = "no model";
    for (const WarmStartReport& r : {used, none}) {
        WarmStartReport back;
        std::string err;
        check(parse_warm_start_report(warm_start_report_json(r), back, err), "round trip: " + err);
        check(back.outcome.used == r.outcome.used && back.outcome.model_id == r.outcome.model_id &&
                  back.outcome.reason == r.outcome.reason && std::fabs(back.query_ms - r.query_ms) < 1e-6,
              "round trip keeps every field");
    }

    TonematchReport rep;
    rep.cls = InstrumentClass::Guitar;
    rep.reference = "a.wav";
    rep.region_start_s = 1.0;
    rep.region_end_s = 11.0;
    rep.evaluations = 5;
    rep.budget = 60;
    rep.reference_features = reference_features();
    rep.result_features = reference_features();
    rep.proposal = tonematch::guitar_seed_chain(guitar_profile());
    std::string text, err;
    check(tonematch_report_to_json(rep, text, err) && text.find("warm_start") == std::string::npos,
          "no warm_start key when the pass was not asked: " + err);
    rep.warm_start = none;
    check(tonematch_report_to_json(rep, text, err) && text.find("\"warm_start\"") != std::string::npos, "the key is written: " + err);
    TonematchReport back;
    check(parse_tonematch_report(text, back, err) && back.warm_start && back.warm_start->outcome.reason == "no model",
          "and parsed back: " + err);
    check(warm_start_line(back.warm_start->outcome) == "warm_start: none (no model)", "the line for a fallback");
}

}  // namespace

int main() {
    test_prediction_builds_a_seed();
    test_the_query_is_timed_and_limited();
    test_bad_answers_are_refused();
    test_the_input_is_the_feature_vector();
    test_the_loader_refuses();
    test_the_flag_and_the_factory();
    test_the_report_field();
    if (failures()) {
        std::fprintf(stderr, "%d failure(s)\n", failures());
        return 1;
    }
    std::puts("analyze_predictor_ort: ok");
    return 0;
}
