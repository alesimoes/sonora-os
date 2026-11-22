// SPDX-License-Identifier: GPL-3.0-or-later
#include "neural_fit.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>

#include "fit_files.h"
#include "fit_verify.h"
#include "sonora/ampcab/card_training.h"
#include "sonora/ampcab/nam_file.h"
#include "sonora/analyze/instrument_profile.h"
#include "sonora/analyze/tonematch_report.h"
#include "session_assets.h"
#include "tiers.h"
#include "tone_audio.h"
#include "tonematch_pipeline.h"

namespace sonora::analyze::neural {
namespace {

namespace fs = std::filesystem;
namespace tm = sonora::tonematch;

// The baseline search as progress lines of the baseline phase.
class BaselineRelay final : public SearchProgress {
public:
    BaselineRelay(ProgressSink& sink, const std::atomic<bool>& cancel) : sink_(sink), cancel_(cancel) {}
    void on_evaluation(int evaluation, int budget, double, const std::vector<FeatureResidual>& best) override {
        if (evaluation % kSearchPopulation != 1 && evaluation != budget) return;
        TrainerProgress p;
        p.phase = FitPhase::Baseline;
        p.step = evaluation;
        p.total_steps = budget;
        for (const auto& r : best)
            if (std::isfinite(r.distance)) p.scores.emplace_back(r.family + "." + r.value, static_cast<float>(r.distance));
        sink_.on_progress(p);
    }
    bool cancelled() const override { return cancel_.load(); }

private:
    ProgressSink& sink_;
    const std::atomic<bool>& cancel_;
};

// The trainer owns warm start and fitting; baseline and verifying are ours,
// so its lines for those, or any that go back a phase, are dropped.
class TrainerRelay final : public ProgressSink {
public:
    explicit TrainerRelay(ProgressSink& sink) : sink_(sink) {}
    void on_progress(const TrainerProgress& p) override {
        if (p.phase != FitPhase::WarmStart && p.phase != FitPhase::Fitting) return;
        if (static_cast<int>(p.phase) < static_cast<int>(last_)) return;
        last_ = p.phase;
        sink_.on_progress(p);
    }

private:
    ProgressSink& sink_;
    FitPhase last_ = FitPhase::WarmStart;
};

void emit_verifying(ProgressSink& sink, long step) {
    TrainerProgress p;
    p.phase = FitPhase::Verifying;
    p.step = step;
    p.total_steps = 1;
    sink.on_progress(p);
}

// The state every report is built from once the baseline exists.
struct Frame {
    const FitInput& in;
    InstrumentProfile profile;
    TonematchReport base;
    double baseline = 0.0;
    MonoBuffer reference48;
    MonoBuffer di48;
};

TonematchNeuralReport chain_report(const Frame& f, FitStop stop) {
    TierRequest req;
    req.mode = f.in.mode;
    req.reference = &f.base.reference_features;
    req.ours = &f.base.result_features;
    req.producer = "chain";
    const TierResult t = evaluate_tiers(req, f.profile);
    TonematchNeuralReport r;
    r.mode = f.in.mode;
    r.tier = t.tier;
    r.kept = Kept::Chain;
    r.stop = stop;
    r.baseline_score = static_cast<float>(f.baseline);
    r.features = t.rows;
    return r;
}

bool architecture_of(const ampcab::NamModel& m, tm::Architecture& out) {
    if (m.architecture == "WaveNet") out = tm::Architecture::WaveNetFeather;
    else if (m.architecture == "LSTM") out = tm::Architecture::Lstm;
    else return false;
    return true;
}

bool write_work_files(const Frame& f, const FitInput& in, FitDeps& d, std::string& job_file, std::string& error) {
    MonoBuffer teacher;
    if (!d.renderer.render(f.base.proposal, f.di48, teacher, error)) return false;
    const fs::path dir(in.work_dir);
    JobSpec spec;
    spec.mode = in.mode;
    spec.best_budget = in.budget == FitBudget::Best;
    spec.good_enough = in.good_enough;
    spec.quick = in.quick;
    spec.baseline_score = f.baseline;
    spec.has_pair = in.has_pair;
    const std::string job = job_text(spec, error);
    if (job.empty()) return false;
    std::error_code ec;
    fs::create_directories(dir / kOutDir, ec);
    if (!write_mono_wav((dir / "reference.wav").string(), f.reference48, error) ||
        !write_mono_wav((dir / "di.wav").string(), f.di48, error) ||
        !write_mono_wav((dir / "teacher.wav").string(), teacher, error) ||
        (in.has_pair && !write_mono_wav((dir / "pair_dry.wav").string(), f.di48, error)))
        return false;
    job_file = (dir / kJobFile).string();
    std::ofstream jf(job_file, std::ios::binary | std::ios::trunc);
    jf << job;
    if (!jf.good()) {
        error = job_file + ": cannot write the job";
        return false;
    }
    return true;
}

// The network won on score: its report, its asset and its card.
FitStatus keep_network(const Frame& f, const TrainerResult& res, const ampcab::NamModel& model,
                       const std::string& model_bytes, const Verified& v, FitStop stop, FitOutcome& out) {
    const FitInput& in = f.in;
    ModelFiles files;
    files.model_bytes = model_bytes;
    architecture_of(model, files.architecture);
    if (!res.eco_path.empty()) {
        std::string eco, err;
        ampcab::NamModel eco_model;
        if (read_file(res.eco_path, eco) && ampcab::parse_nam(eco, &eco_model, &err)) files.eco_bytes = eco;
        else out.notes.push_back("the eco variant was dropped: " + (err.empty() ? std::string("unreadable") : err));
    }
    TierRequest req;
    req.mode = in.mode;
    req.reference = &f.base.reference_features;
    req.ours = &v.features;
    req.has_esr = v.has_esr;
    req.esr = v.esr;
    const TierResult t = evaluate_tiers(req, f.profile);

    TonematchNeuralReport r;
    r.mode = in.mode;
    r.tier = t.tier;
    r.kept = Kept::Neural;
    r.stop = stop;
    r.baseline_score = static_cast<float>(f.baseline);
    r.has_model = true;
    r.neural_score = static_cast<float>(v.score);
    r.model = asset_for(files);
    r.features = t.rows;

    tm::TonematchBlock b;
    b.mode = in.mode;
    b.reference_sha256 = in.reference_sha256;
    b.di_take_id = in.di_take_id;
    b.region_start_s = in.region_start_s;
    b.region_end_s = in.region_end_s;
    b.base_model_id = res.base_model_id;
    b.separator_id = in.mode == tm::Mode::Mix ? in.separator_id : std::string();
    b.separator_licence = in.mode == tm::Mode::Mix ? in.separator_licence : std::string();
    b.baseline_score = r.baseline_score;
    b.scores = row_scores(t.rows);
    b.scores.emplace_back("neural_score", r.neural_score);
    b.tier = t.tier;
    b.eco_variant_sha256 = r.model.eco_sha256;
    const bool nc = res.weights_use == tm::LicenceLabel::PersonalNonCommercial ||
                    ampcab::is_non_commercial_licence(b.separator_licence);
    b.licence_label = nc ? tm::LicenceLabel::PersonalNonCommercial : tm::LicenceLabel::Distributable;
    const std::vector<std::string> refusals = tm::validate_tonematch(b);
    if (!refusals.empty()) {
        out.error = "tonematch-neural: the card is refused: " + refusals.front();
        return FitStatus::Failed;
    }
    const std::string card = card_text(r.model, res.training, b, out.error);
    if (card.empty() || !store_assets(in.session_dir, r.model, files, card, out.error)) return FitStatus::Failed;
    out.report = std::move(r);
    out.has_report = true;
    return FitStatus::Done;
}

}  // namespace

namespace {

FitStatus fit_impl(const FitInput& in, FitDeps& d, FitOutcome& out) {
    out = FitOutcome{};
    Frame f{in, guitar_profile(), {}, 0.0, {}, {}};
    std::string& error = out.error;

    tonematch::PipelineInput pin;
    pin.profile = f.profile;
    pin.region_start_s = in.region_start_s;
    pin.region_end_s = in.region_end_s;
    pin.isolate = IsolateMode::None;  // isolated by the caller already
    pin.reference = in.reference;
    pin.di = in.di;
    pin.captures_installed = in.captures_installed;
    pin.budget = in.search_budget;
    BaselineRelay baseline_relay(d.sink, d.cancel);
    bool cancelled = false;
    if (!tonematch::run_tonematch(pin, d.renderer, d.searcher, baseline_relay, f.base, cancelled, error))
        return FitStatus::Failed;
    if (cancelled) return FitStatus::Cancelled;
    f.baseline = normalised_score(f.profile, f.base.proposal.residuals);

    if (!tonematch::resample_mono(in.reference, tonematch::kAnalysisRate, f.reference48, error) ||
        !tonematch::resample_mono(in.di, tonematch::kAnalysisRate, f.di48, error))
        return FitStatus::Failed;
    std::string job_file;
    if (!write_work_files(f, in, d, job_file, error)) return FitStatus::Failed;

    TrainerRelay relay(d.sink);
    std::string run_error;
    const bool ran = d.trainer.run(job_file, d.cancel, relay, run_error);
    const bool was_cancelled = d.cancel.load();
    const FitStatus no_model = was_cancelled ? FitStatus::Cancelled : FitStatus::Done;
    const FitStop no_model_stop = was_cancelled ? FitStop::Cancelled : FitStop::Done;
    auto chain_stands = [&](const std::string& why) {
        if (!why.empty()) out.notes.push_back(why + "; the native chain stands");
        out.report = chain_report(f, no_model_stop);
        out.has_report = true;
        return no_model;
    };
    if (!ran) return chain_stands("the trainer failed: " + run_error);

    TrainerResult res;
    bool absent = false;
    std::string result_error;
    if (!read_trainer_result((fs::path(in.work_dir) / kOutDir).string(), res, absent, result_error))
        return chain_stands(result_error);
    if (absent) return chain_stands(was_cancelled ? "" : "the trainer produced no model");

    std::string model_bytes, err;
    ampcab::NamModel model;
    if (!read_file(res.model_path, model_bytes) || !ampcab::parse_nam(model_bytes, &model, &err))
        return chain_stands("the trained model is refused: " + (err.empty() ? std::string("unreadable") : err));
    tm::Architecture arch;
    if (!architecture_of(model, arch)) return chain_stands("the trained model has an unsupported architecture");

    VerifyContext vctx;
    if (!prepare_verify_context(f.profile, f.base.reference_features, in.di, in.mode, in.has_pair ? &f.di48 : nullptr,
                                in.has_pair ? &f.reference48 : nullptr, vctx, error))
        return FitStatus::Failed;
    emit_verifying(d.sink, 0);
    Verified v;
    if (!verify_model(model, vctx, v, err)) return chain_stands("the trained model could not be verified: " + err);
    emit_verifying(d.sink, 1);

    // Never worse than the chain (ADR-0324 §3).
    if (!(v.score < f.baseline))
        return chain_stands("the network scored " + std::to_string(v.score).substr(0, 6) + " against the chain's " +
                            std::to_string(f.baseline).substr(0, 6));
    const FitStop stop = was_cancelled ? FitStop::Cancelled : res.stop;
    const FitStatus st = keep_network(f, res, model, model_bytes, v, stop, out);
    if (st != FitStatus::Done) return st;
    return was_cancelled ? FitStatus::Cancelled : FitStatus::Done;
}

}  // namespace

FitStatus run_neural_fit(const FitInput& in, FitDeps& d, FitOutcome& out) {
    const FitStatus st = fit_impl(in, d, out);
    if (!out.has_report) return st;
    // Every report leaves through its own contract: a fit that would write
    // one the window refuses fails here, with the reason.
    TonematchNeuralReport back;
    const std::vector<std::string> refusals = parse_neural_report(format_neural_report(out.report), back);
    if (refusals.empty()) return st;
    out.error = "tonematch-neural: the report is refused by its own contract: " + refusals.front();
    out.has_report = false;
    return FitStatus::Failed;
}

}  // namespace sonora::analyze::neural
