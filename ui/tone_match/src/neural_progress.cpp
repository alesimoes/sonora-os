// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_tone_match/neural_progress.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace sonora::ui_tone_match {

namespace {

std::string fixed(double v, int d) {
    char b[48];
    std::snprintf(b, sizeof b, "%.*f", d, v);
    return b;
}

}  // namespace

const char* nstate_name(NState s) noexcept {
    switch (s) {
    case NState::None: return "none";
    case NState::NoBaseModel: return "no_base_model";
    case NState::NoModelFitted: return "no_model_fitted";
    case NState::DryMissing: return "dry_missing";
    case NState::NoAlignment: return "no_alignment";
    case NState::GpuUnavailable: return "gpu_unavailable";
    case NState::Fitting: return "fitting";
    case NState::GoodEnough: return "good_enough";
    case NState::BudgetReached: return "budget_reached";
    case NState::Cancelled: return "cancelled";
    case NState::Interrupted: return "interrupted";
    case NState::Failed: return "failed";
    case NState::NotReached: return "not_reached";
    case NState::KeptNeural: return "kept_neural";
    case NState::KeptChain: return "kept_chain";
    case NState::ModelMissing: return "model_missing";
    case NState::ModelDamaged: return "model_damaged";
    case NState::EcoInUse: return "eco_in_use";
    case NState::NoVariantFits: return "no_variant_fits";
    case NState::EditedAfterFit: return "edited_after_fit";
    case NState::Applied: return "applied";
    case NState::SavedAsPreset: return "saved_as_preset";
    case NState::Reloading: return "reloading";
    }
    return "none";
}

Phase phase_of(analyze::FitPhase p) noexcept {
    switch (p) {
    case analyze::FitPhase::Baseline: return Phase::Baseline;
    case analyze::FitPhase::WarmStart: return Phase::WarmStart;
    case analyze::FitPhase::Fitting: return Phase::Fitting;
    case analyze::FitPhase::Verifying: break;
    }
    return Phase::Verifying;
}

const char* phase_key(Phase p) noexcept {
    switch (p) {
    case Phase::Baseline: return "baseline";
    case Phase::WarmStart: return "warm_start";
    case Phase::Fitting: return "fitting";
    case Phase::Verifying: break;
    }
    return "verifying";
}

std::string phase_label(Phase p) {
    switch (p) {
    case Phase::Baseline: return "Baseline";
    case Phase::WarmStart: return "Warm start";
    case Phase::Fitting: return "Fitting";
    case Phase::Verifying: break;
    }
    return "Verifying";
}

std::string phase_text(Phase p) {
    switch (p) {
    case Phase::Baseline: return "Native chain search (about a minute)";
    case Phase::WarmStart: return "Teaching the model the native chain's sound";
    case Phase::Fitting: return "Fitting to the reference";
    case Phase::Verifying: break;
    }
    return "Checking the model through the plugin's own engine";
}

std::vector<PhaseView> phase_stepper(Phase current, bool finished) {
    std::vector<PhaseView> out;
    for (Phase p : {Phase::Baseline, Phase::WarmStart, Phase::Fitting, Phase::Verifying}) {
        PhaseView v;
        v.label = phase_label(p);
        v.key = phase_key(p);
        if (finished || static_cast<int>(p) < static_cast<int>(current)) v.state = "done";
        else v.state = p == current ? "current" : "pending";
        out.push_back(std::move(v));
    }
    return out;
}

std::string eta_text(const analyze::TrainerProgress& p) {
    const bool last = p.total_steps > 0 && p.step >= p.total_steps;
    if (p.eta_s <= 0.0f && !last) return "estimating";
    if (p.eta_s < 60.0f) return "under a minute left";
    const long min = std::lround(p.eta_s / 60.0f);
    return "about " + std::to_string(min) + " min left";
}

std::string count_text(const analyze::TrainerProgress& p) {
    return "Step " + std::to_string(p.step) + " / " + std::to_string(p.total_steps);
}

double progress_fraction(const analyze::TrainerProgress& p) {
    if (p.total_steps <= 0) return 0.0;
    return std::clamp(static_cast<double>(p.step) / static_cast<double>(p.total_steps), 0.0, 1.0);
}

bool find_score(const analyze::TrainerProgress& p, const char* name, float& out) {
    for (const auto& s : p.scores)
        if (s.first == name && std::isfinite(s.second)) {
            out = s.second;
            return true;
        }
    return false;
}

namespace {

double bar_fill(float baseline, float score) {
    if (baseline <= 0.0f || score < 0.0f) return 0.0;
    return std::clamp(static_cast<double>(score) / (2.0 * baseline), 0.0, 1.0);
}

}  // namespace

ScoreCardView baseline_card(float baseline) {
    ScoreCardView c;
    c.title = "Native chain";
    if (baseline >= 0.0f) {
        c.score = fixed(baseline, 2);
        c.fill = bar_fill(baseline, baseline);
        c.note = "baseline";
    }
    return c;
}

ScoreCardView neural_card(float baseline, float neural, bool beats) {
    ScoreCardView c;
    c.title = "Neural model";
    if (neural >= 0.0f) {
        c.score = fixed(neural, 2);
        c.fill = bar_fill(baseline, neural);
    }
    c.note = beats ? "beats baseline" : "Not yet better than the baseline";
    return c;
}

std::string budget_line(Budget b) {
    return b == Budget::Fast ? "Fast: about 10 min on GPU, 45 min on CPU." : "Best: about 30 min on GPU.";
}

}  // namespace sonora::ui_tone_match
