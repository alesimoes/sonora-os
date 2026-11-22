// SPDX-License-Identifier: GPL-3.0-or-later
//
// The neural Tone Match fit end to end with a fake trainer (ADR-0324 §2-§3,
// plan ai.tone_match_neural §7): a known-truth network as the reference, the
// trainer replaced by an in-process fake that obeys the protocol (job file
// in, progress lines and result file out). Covered: the network that beats
// the chain is kept and stored with its card; the chain that beats the
// network is kept and the session is left alone; capture mode and its
// held-out error; the licence label; a failed, empty, corrupt or cancelled
// trainer. Synthetic audio, the repository's own test networks, no clock.
#include <atomic>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "fit_files.h"
#include "model_run.h"
#include "neural_fit.h"
#include "sonora/analyze/tonematch_neural_fakes.h"
#include "sonora/sha256.h"
#include "tone_searcher.h"
#include "tonematch_pipeline.h"
#include "tonematch_synth.h"

using namespace sonora::analyze;
using namespace sonora::analyze::neural;
using namespace sonora::analyze::test;
namespace ntm = sonora::tonematch;
namespace fs = std::filesystem;

namespace {

constexpr int kSearchEvaluations = 12;  // one CMA-ES generation: the suite tests the plumbing, the search has its own tests

std::string nets(const char* file) { return std::string(TMN_NETS_DIR) + "/" + file; }

struct Plan {
    std::string model = "feather.nam";
    std::string eco = "lstm_1x16.nam";
    std::string weights_use = "distributable";
    std::string stop = "done";
    bool fail = false;           // run() reports a failure
    bool write_result = true;
    bool corrupt_model = false;
    std::atomic<bool>* cancel_when_run = nullptr;  // the operator cancels while it trains
};

class FakeTrainer final : public TrainerRunner {
public:
    explicit FakeTrainer(Plan p) : plan_(std::move(p)) {}
    bool available(std::string&) const override { return true; }
    bool run(const std::string& job_file, const std::atomic<bool>&, ProgressSink& sink, std::string& error) override {
        ++runs;
        read_file(job_file, job);
        // Every phase, the trainer's own baseline and verifying lines too:
        // the orchestrator keeps the ones that are the trainer's to give.
        for (const std::string& line : fakes::fake_trainer_lines(2)) {
            TrainerProgress p;
            if (parse_progress_line(line, p).empty()) sink.on_progress(p);
        }
        if (plan_.cancel_when_run) plan_.cancel_when_run->store(true);
        if (plan_.fail) {
            error = "boom";
            return false;
        }
        if (!plan_.write_result) return true;
        const fs::path out = fs::path(job_file).parent_path() / kOutDir;
        fs::create_directories(out);
        if (plan_.corrupt_model) std::ofstream(out / "model.nam") << "not a model";
        else fs::copy_file(nets(plan_.model.c_str()), out / "model.nam");
        if (!plan_.eco.empty()) fs::copy_file(nets(plan_.eco.c_str()), out / "eco.nam");
        std::ofstream(out / "result.json")
            << R"({"schema":"sonora.tonematch.result/1","stop":")" << plan_.stop
            << R"(","model":"model.nam",)" << (plan_.eco.empty() ? "" : R"("eco":"eco.nam",)")
            << R"("architecture":"wavenet_feather","base_model_id":"base-a","weights_use":")" << plan_.weights_use
            << R"(","training":{"pipeline":"training/tonematch","seed":1}})";
        return true;
    }
    int runs = 0;
    std::string job;

private:
    Plan plan_;
};

class Lines final : public ProgressSink {
public:
    void on_progress(const TrainerProgress& p) override { all.push_back(p); }
    std::vector<TrainerProgress> all;
};

struct Fixture {
    std::string session, work;
};

Fixture fresh(const char* name) {
    static const std::string root = scratch_dir("neural_fit");  // emptied once, not per fixture
    const fs::path base = fs::path(root) / name;
    fs::create_directories(base / "session");
    fs::create_directories(base / "work");
    return {(base / "session").string(), (base / "work").string()};
}

bool load_net(const char* file, sonora::ampcab::NamModel& m) {
    std::string bytes, err;
    return read_file(nets(file), bytes) && sonora::ampcab::parse_nam(bytes, &m, &err);
}

FitInput base_input(const Fixture& fx, ntm::Mode mode, const MonoBuffer& reference, const MonoBuffer& di) {
    FitInput in;
    in.mode = mode;
    in.reference = reference;
    in.di = di;
    in.reference_sha256 = std::string(64, 'c');
    in.di_take_id = "take-7";
    in.region_start_s = 0.0f;
    in.region_end_s = 12.0f;
    in.search_budget = kSearchEvaluations;
    in.quick = true;
    in.session_dir = fx.session;
    in.work_dir = fx.work;
    return in;
}

struct Run {
    FitStatus status;
    FitOutcome out;
    Lines lines;
    std::string job;
};

Run run_fit(const FitInput& in, Plan plan, std::atomic<bool>& cancel, int* trainer_runs = nullptr) {
    Run r;
    tonematch::NativeChainRenderer renderer;
    tonematch::CmaToneSearcher searcher;
    FakeTrainer trainer(std::move(plan));
    FitDeps deps{renderer, searcher, trainer, r.lines, cancel};
    r.status = run_neural_fit(in, deps, r.out);
    r.job = trainer.job;
    if (trainer_runs) *trainer_runs = trainer.runs;
    return r;
}

bool has_assets(const Fixture& fx) { return fs::exists(fs::path(fx.session) / "assets"); }

std::string row_summary(const TonematchNeuralReport& r) {
    std::string s;
    for (const auto& f : r.features) s += " " + f.name + "=" + std::to_string(f.residual).substr(0, 5) + (f.passed ? "" : "!");
    return s;
}

// The progress a window would draw: phases in order, the baseline and
// verifying lines ours, whatever the trainer printed for them dropped.
void check_progress(const Lines& l, const char* what) {
    bool saw_base = false, saw_fit = false;
    int last = 0;
    for (const TrainerProgress& p : l.all) {
        const int ph = static_cast<int>(p.phase);
        check(ph >= last, std::string(what) + ": phases never go back");
        last = ph;
        if (p.phase == FitPhase::Baseline) saw_base = true, check(p.total_steps == kSearchEvaluations, std::string(what) + ": baseline lines are the search's");
        if (p.phase == FitPhase::Fitting) saw_fit = true;
        if (p.phase == FitPhase::Verifying) check(p.total_steps == 1, std::string(what) + ": verifying lines are ours");
    }
    check(saw_base && saw_fit, std::string(what) + ": baseline and the trainer's fitting lines both reach the window");
    check(!l.all.empty() && l.all.back().phase == FitPhase::Verifying, std::string(what) + ": ends verifying");
}

void check_job(const std::string& text, const char* mode, bool pair) {
    sonora::json::Value j;
    sonora::json::Error err;
    check(sonora::json::parse(text, j, err) && j.is_object(), "the job is JSON");
    check(j.find("schema") && j.find("schema")->text() == kJobSchema && j.find("mode")->text() == mode &&
              j.find("teacher") && j.find("out_dir")->text() == "out" && (j.find("pair_dry") != nullptr) == pair,
          std::string("the job names its mode, teacher and out_dir (") + mode + ")");
}

void test_neural_wins() {
    const Fixture fx = fresh("wins");
    sonora::ampcab::NamModel net;
    check(load_net("feather.nam", net), "load the truth network");
    MonoBuffer reference;
    std::string err;
    check(run_nam(net, synth_di(12.0, 7, 1.3), reference, err), err);
    std::atomic<bool> cancel{false};
    Run r = run_fit(base_input(fx, ntm::Mode::Isolated, reference, synth_di(12.0, 9, 1.1)), Plan{}, cancel);
    check(r.status == FitStatus::Done && r.out.has_report, "isolated fit done: " + r.out.error);
    const TonematchNeuralReport& rep = r.out.report;
    std::printf("  isolated: baseline %.3f neural %.3f tier %s rows%s\n", rep.baseline_score, rep.neural_score,
                ntm::tier_name(rep.tier), row_summary(rep).c_str());
    check(rep.kept == Kept::Neural && rep.has_model && rep.neural_score < rep.baseline_score,
          "the network that beats the chain is kept");
    check(ntm::tier_within(rep.tier, ntm::Tier::Matched), "a stem is never Exact");
    check(rep.stop == FitStop::Done && rep.mode == ntm::Mode::Isolated, "stop and mode");
    check_progress(r.lines, "isolated");
    check_job(r.job, "isolated", false);

    std::string bytes, eco;
    check(read_file(nets("feather.nam"), bytes) && read_file(nets("lstm_1x16.nam"), eco), "read the networks");
    check(rep.model.sha256 == sonora::sha256_hex(bytes) && rep.model.eco_sha256 == sonora::sha256_hex(eco), "model and eco by their hashes");
    const fs::path session(fx.session);
    std::string held;
    check(read_file((session / rep.model.relative_path).string(), held) && held == bytes &&
              fs::exists(session / rep.model.eco_relative_path),
          "model and eco are in the session");
    std::string card;
    check(read_file((session / ntm::card_relative_path(rep.model.sha256)).string(), card), "the card is there");
    sonora::json::Value root;
    sonora::json::Error perr;
    ntm::TonematchBlock b;
    check(sonora::json::parse(card, root, perr) && root.find("tonematch") &&
              ntm::read_tonematch(*root.find("tonematch"), b).empty() && ntm::validate_tonematch(b).empty(),
          "the card's tonematch block reads and validates");
    check(b.reference_sha256 == std::string(64, 'c') && b.di_take_id == "take-7" && b.tier == rep.tier &&
              b.baseline_score == rep.baseline_score && b.base_model_id == "base-a" &&
              b.eco_variant_sha256 == rep.model.eco_sha256 && b.licence_label == ntm::LicenceLabel::Distributable,
          "the card records the reference by hash, the take, the baseline and the tier");
    check(root.find("training") && root.find("training")->find("pipeline")->text() == "training/tonematch",
          "the trainer's training block is carried verbatim");
    // "wavenet_feather" is the architecture class the trainer reports (the
    // card's model.architecture), not a file: the file is what must not leak.
    check(card.find("feather.nam") == std::string::npos && card.find(".wav") == std::string::npos,
          "no file name of the reference or the DI reaches the card");
}

void test_capture() {
    const Fixture fx = fresh("capture");
    sonora::ampcab::NamModel net;
    check(load_net("feather.nam", net), "load");
    const MonoBuffer dry = synth_di(12.0, 7, 1.3);
    MonoBuffer wet;
    std::string err;
    check(run_nam(net, dry, wet, err), err);
    FitInput in = base_input(fx, ntm::Mode::Capture, wet, dry);
    in.has_pair = true;
    Plan plan;
    plan.weights_use = "personal_non_commercial";
    std::atomic<bool> cancel{false};
    Run r = run_fit(in, plan, cancel);
    check(r.status == FitStatus::Done && r.out.has_report, "capture fit done: " + r.out.error);
    const TonematchNeuralReport& rep = r.out.report;
    std::printf("  capture: baseline %.3f neural %.3f tier %s rows%s\n", rep.baseline_score, rep.neural_score,
                ntm::tier_name(rep.tier), row_summary(rep).c_str());
    const FeatureRow* esr = nullptr;
    for (const auto& f : rep.features)
        if (f.name == "esr") esr = &f;
    check(esr && esr->residual < 0.001f && esr->passed, "the held-out error of the exact network is ~0 and passes");
    check(rep.kept == Kept::Neural && rep.tier == ntm::Tier::Exact, "the exact network reaches Exact capture");
    check_job(r.job, "capture", true);
    std::string card;
    sonora::json::Value root;
    sonora::json::Error perr;
    ntm::TonematchBlock b;
    check(read_file((fs::path(fx.session) / ntm::card_relative_path(rep.model.sha256)).string(), card) &&
              sonora::json::parse(card, root, perr) && ntm::read_tonematch(*root.find("tonematch"), b).empty(),
          "card");
    check(b.licence_label == ntm::LicenceLabel::PersonalNonCommercial, "NC weights make the model NC");

    // The same pair with a network that is not the truth: ESR says so, and
    // the tier drops from Exact.
    const Fixture fx2 = fresh("capture_wrong");
    Plan wrong;
    wrong.model = "gated.nam";
    wrong.eco = "";
    Run w = run_fit(base_input(fx2, ntm::Mode::Capture, wet, dry), wrong, cancel);
    check(w.status == FitStatus::Done && w.out.has_report, "wrong-network fit: " + w.out.error);
    check(w.out.report.tier != ntm::Tier::Exact, "a network that is not the truth is not Exact capture");
}

void test_chain_wins() {
    const Fixture fx = fresh("chain");
    // The truth is the baseline's own starting chain: the search cannot do
    // worse than its seed, and a random network cannot do better.
    const ChainProposal seed = tonematch::guitar_seed_chain(guitar_profile());
    MonoBuffer reference;
    check(render_through(seed, synth_di(12.0, 7, 1.3), reference), "render the truth");
    Plan plan;
    plan.model = "lstm_1x16.nam";
    plan.eco = "";
    std::atomic<bool> cancel{false};
    // The operator's DI is the reference's own playing (as in
    // test_tonematch_command): two different note schedules measure some
    // 4 dB apart in spectrum through one and the same chain, past every gate.
    Run r = run_fit(base_input(fx, ntm::Mode::Isolated, reference, synth_di(12.0, 7, 1.3)), plan, cancel);
    check(r.status == FitStatus::Done && r.out.has_report, "fit done: " + r.out.error);
    const TonematchNeuralReport& rep = r.out.report;
    std::printf("  chain: baseline %.3f tier %s rows%s\n", rep.baseline_score, ntm::tier_name(rep.tier), row_summary(rep).c_str());
    check(rep.kept == Kept::Chain && !rep.has_model, "a network that does not beat the chain is not kept");
    check(!has_assets(fx), "and the session is untouched: no assets folder");
    bool said = false;
    for (const auto& n : r.out.notes) said = said || n.find("the native chain stands") != std::string::npos;
    check(said, "the operator is told the chain stands");
    check(rep.tier != ntm::Tier::NotReached, "the chain that matched its own seed reaches a tier");
}

void test_mix_nc() {
    const Fixture fx = fresh("mix");
    sonora::ampcab::NamModel net;
    check(load_net("feather.nam", net), "load");
    MonoBuffer reference;
    std::string err;
    check(run_nam(net, synth_di(12.0, 7, 1.3), reference, err), err);
    FitInput in = base_input(fx, ntm::Mode::Mix, reference, synth_di(12.0, 9, 1.1));
    in.separator_id = "onnx:demo-separator";
    in.separator_licence = "CC-BY-NC-4.0";
    std::atomic<bool> cancel{false};
    Run r = run_fit(in, Plan{}, cancel);
    check(r.status == FitStatus::Done && r.out.has_report, "mix fit done: " + r.out.error);
    check(ntm::tier_within(r.out.report.tier, ntm::Tier::Approximate), "a mix is never above Approximate");
    std::string card;
    sonora::json::Value root;
    sonora::json::Error perr;
    ntm::TonematchBlock b;
    check(read_file((fs::path(fx.session) / ntm::card_relative_path(r.out.report.model.sha256)).string(), card) &&
              sonora::json::parse(card, root, perr) && ntm::read_tonematch(*root.find("tonematch"), b).empty(),
          "card");
    check(b.licence_label == ntm::LicenceLabel::PersonalNonCommercial && b.separator_id == "onnx:demo-separator" &&
              b.separator_licence == "CC-BY-NC-4.0",
          "an NC separator makes the model NC and is recorded on the card");

    // A mix with no separator named is refused by the card's own policy.
    const Fixture fx2 = fresh("mix_nosep");
    Run bad = run_fit(base_input(fx2, ntm::Mode::Mix, reference, synth_di(12.0, 9, 1.1)), Plan{}, cancel);
    check(bad.status == FitStatus::Failed && bad.out.error.find("separator") != std::string::npos && !has_assets(fx2),
          "a mix with no separator recorded fails, and writes nothing: " + bad.out.error);
}

void test_trainer_failures() {
    const ChainProposal seed = tonematch::guitar_seed_chain(guitar_profile());
    MonoBuffer reference;
    check(render_through(seed, synth_di(12.0, 7, 1.3), reference), "render the truth");
    const MonoBuffer di = synth_di(12.0, 9, 1.1);
    std::atomic<bool> cancel{false};
    struct Case {
        const char* name;
        Plan plan;
        const char* note;
    } cases[3];
    cases[0] = {"failed", {}, "the trainer failed: boom"};
    cases[0].plan.fail = true;
    cases[1] = {"empty", {}, "the trainer produced no model"};
    cases[1].plan.write_result = false;
    cases[2] = {"corrupt", {}, "the trained model is refused"};
    cases[2].plan.corrupt_model = true;
    for (Case& c : cases) {
        const Fixture fx = fresh(c.name);
        Run r = run_fit(base_input(fx, ntm::Mode::Isolated, reference, di), c.plan, cancel);
        check(r.status == FitStatus::Done && r.out.has_report && r.out.report.kept == Kept::Chain && !r.out.report.has_model,
              std::string(c.name) + ": the chain's report stands: " + r.out.error);
        bool said = false;
        for (const auto& n : r.out.notes) said = said || n.find(c.note) != std::string::npos;
        check(said, std::string(c.name) + ": the operator is told why ('" + c.note + "')");
        check(!has_assets(fx), std::string(c.name) + ": nothing is written to the session");
    }
}

void test_cancel() {
    sonora::ampcab::NamModel net;
    check(load_net("feather.nam", net), "load");
    MonoBuffer reference;
    std::string err;
    check(run_nam(net, synth_di(12.0, 7, 1.3), reference, err), err);
    const MonoBuffer di = synth_di(12.0, 9, 1.1);

    // Cancelled before the search ends: no report, the trainer never ran.
    {
        const Fixture fx = fresh("cancel_early");
        std::atomic<bool> cancel{true};
        int runs = -1;
        Run r = run_fit(base_input(fx, ntm::Mode::Isolated, reference, di), Plan{}, cancel, &runs);
        check(r.status == FitStatus::Cancelled && !r.out.has_report && runs == 0 && !has_assets(fx),
              "a cancel in the baseline: Cancelled, no report, no trainer, session untouched");
    }
    // Cancelled while training, a model that beats the chain: kept, and the
    // report says cancelled.
    {
        const Fixture fx = fresh("cancel_model");
        std::atomic<bool> cancel{false};
        Plan p;
        p.cancel_when_run = &cancel;
        p.stop = "cancelled";
        Run r = run_fit(base_input(fx, ntm::Mode::Isolated, reference, di), p, cancel);
        check(r.status == FitStatus::Cancelled && r.out.has_report && r.out.report.stop == FitStop::Cancelled &&
                  r.out.report.kept == Kept::Neural && has_assets(fx),
              "a cancel keeps the best model when it beats the chain, and says cancelled");
    }
    // Cancelled while training, no checkpoint: the chain, session untouched.
    {
        const Fixture fx = fresh("cancel_empty");
        std::atomic<bool> cancel{false};
        Plan p;
        p.cancel_when_run = &cancel;
        p.write_result = false;
        Run r = run_fit(base_input(fx, ntm::Mode::Isolated, reference, di), p, cancel);
        check(r.status == FitStatus::Cancelled && r.out.has_report && r.out.report.kept == Kept::Chain &&
                  r.out.report.stop == FitStop::Cancelled && !has_assets(fx),
              "a cancel with no model leaves the session untouched");
    }
}

}  // namespace

int main() {
    test_neural_wins();
    test_capture();
    test_chain_wins();
    test_mix_nc();
    test_trainer_failures();
    test_cancel();
    if (failures()) {
        std::fprintf(stderr, "%d check(s) failed\n", failures());
        return 1;
    }
    std::puts("tonematch neural fit: all checks passed");
    return 0;
}
