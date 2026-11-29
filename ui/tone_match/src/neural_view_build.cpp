// SPDX-License-Identifier: GPL-3.0-or-later
//
// NeuralModel::view(): the strings, flags and rows of spec sections 1 to 8.
// Split from neural_model.cpp (transitions) so each file is one concern.
#include <algorithm>
#include <cstdio>
#include <filesystem>

#include "sonora/ui_tone_match/neural_model.h"
#include "sonora/ui_tone_match/tone_match_apply.h"

namespace sonora::ui_tone_match {

namespace {

std::string fixed(double v, int d) {
    char b[48];
    std::snprintf(b, sizeof b, "%.*f", d, v);
    return b;
}

std::string plural(int n, const char* one, const char* many) {
    return std::to_string(n) + " " + (n == 1 ? one : many);
}

const char* mode_key(NeuralMode m) {
    return m == NeuralMode::Capture ? "capture" : (m == NeuralMode::Isolated ? "isolated" : "mix");
}

const char* mode_title(NeuralMode m) {
    return m == NeuralMode::Capture ? "Paired capture" : (m == NeuralMode::Isolated ? "Isolated stem" : "Mix");
}

std::string ceiling_sentence(NeuralMode m) {
    switch (m) {
    case NeuralMode::Capture:
        return "Up to Exact capture. Matches the device chain between DI and microphone, sample by sample.";
    case NeuralMode::Isolated:
        return "Up to Matched. Matches the rig's sound and its level behaviour. Not your strings, hands or playing.";
    case NeuralMode::Mix: break;
    }
    return "Up to Approximate. The mix bus, the room and the other instruments are not recoverable.";
}

// The analyzer relays the trainer's own sentence; two of them have a cause the
// operator can fix, so they are said in the window's words and never as a path
// and a Python error.
std::string failure_text(const std::string& message) {
    if (message.empty()) return "Fit failed: no reason given";
    if (message.find("base library") != std::string::npos || message.find("base model") != std::string::npos)
        return "Fit failed: the base amp models (training/base_library, the .nam files and their manifest) are "
               "missing or do not match their manifest. Install them, or use Apply native chain instead.";
    if (message.find("trainer") != std::string::npos && message.find("not installed") != std::string::npos)
        return "Fit failed: the trainer is not installed on this machine. It is not part of the installed package: "
               "in Sonora's source tree run tools/train.sh setup (about 3 GB), then start Sonora with "
               "SONORA_TRAIN_SH set to the full path of tools/train.sh. Until then use Apply native chain.";
    return "Fit failed: " + message;
}

bool holds(NState s) {
    switch (s) {
    case NState::NoBaseModel:
    case NState::DryMissing:
    case NState::NoAlignment:
    case NState::Interrupted:
    case NState::Failed:
    case NState::ModelMissing:
    case NState::ModelDamaged:
    case NState::NoVariantFits: return true;
    default: return false;
    }
}

}  // namespace

NState NeuralModel::input_state() const {
    if (mode_ == NeuralMode::Capture) {
        if (!base_.inputs().region_ok) return NState::None;
        if (dry_path_.empty()) return NState::DryMissing;
        if (alignment_checked_ && !alignment_found_) return NState::NoAlignment;
    } else if (!inputs_ready()) {
        return NState::None;
    }
    if (base_models_ <= 0) return NState::NoBaseModel;
    if (!cfg_.gpu_available) return NState::GpuUnavailable;
    return NState::None;
}

NState NeuralModel::result_state() const {
    switch (outcome_->kind) {
    case NeuralOutcome::Kind::Cancelled: return NState::Cancelled;
    case NeuralOutcome::Kind::Interrupted: return NState::Interrupted;
    case NeuralOutcome::Kind::Failed: return NState::Failed;
    case NeuralOutcome::Kind::Report: break;
    }
    if (edited_ && tone_.from_fit) return NState::EditedAfterFit;
    if (judged_.badge == TierKind::NotReached) return NState::NotReached;
    if (report_->stop == analyze::FitStop::Budget) return NState::BudgetReached;
    if (report_->stop == analyze::FitStop::GoodEnough) return NState::GoodEnough;
    return report_->kept == analyze::Kept::Neural ? NState::KeptNeural : NState::KeptChain;
}

NState NeuralModel::state_now() const {
    if (running_) return NState::Fitting;
    if (applied_) return NState::Applied;
    if (reloading_) return NState::Reloading;
    switch (plugin_status_) {
    case PluginStatus::ModelMissing: return NState::ModelMissing;
    case PluginStatus::ModelDamaged: return NState::ModelDamaged;
    case PluginStatus::NoVariantFits: return NState::NoVariantFits;
    case PluginStatus::EcoInUse:
    case PluginStatus::Ok: break;
    }
    if (!saved_preset_.empty()) return NState::SavedAsPreset;
    if (outcome_) return result_state();
    return input_state();
}

std::string NeuralModel::status_for(NState s) const {
    switch (s) {
    case NState::None:
        if (!inputs_ready() || base_models_ <= 0 || !cfg_.gpu_available) return {};
        if (mode_ == NeuralMode::Mix && !cfg_.ml_separation) return "Separation is HPSS (local): Approximate at best.";
        return "Ready. Fit runs offline; no network.";
    case NState::NoBaseModel:
        return "No base model installed. Isolated stem and Mix need one; Paired capture needs one for its warm start.";
    case NState::NoModelFitted: return "No model fitted yet: the plugin is bypassed and the signal passes through.";
    case NState::DryMissing: return "Paired capture needs the dry of the same take. Add it, or choose Isolated stem.";
    case NState::NoAlignment:
        return "No alignment between the reference and the dry. Check that both are the same take.";
    case NState::GpuUnavailable: return "No GPU found. Fitting runs on the CPU: Fast takes about 45 min.";
    case NState::Fitting: return "Fitting. The best model so far is shown.";
    case NState::GoodEnough: return "Stopped: good enough. " + tier_word(judged_.badge) + " reached.";
    case NState::BudgetReached:
        return std::string("Stopped at budget: ") + (budget_ == Budget::Fast ? "Fast" : "Best") +
               " limit reached. Not converged. The best model is kept only if it beats the baseline.";
    case NState::Cancelled: return "Fit cancelled. Nothing is written to the session.";
    case NState::Interrupted:
        return "Fit interrupted: the trainer stopped before it wrote a report. No model kept.";
    case NState::Failed:
        return failure_text(outcome_ ? outcome_->message : std::string());
    case NState::NotReached:
        return (judged_.below_approximate > 0
                    ? "Not reached: " + plural(judged_.below_approximate, "feature", "features") + " below Approximate."
                    : std::string("Not reached: the result is below Approximate.")) +
               " Kept: " + (report_->kept == analyze::Kept::Neural ? "neural model" : "native chain") + ".";
    case NState::KeptNeural: return "Kept: neural model. It scores better than the native chain.";
    case NState::KeptChain: return "Kept: native chain. The neural model did not beat it.";
    case NState::ModelMissing:
        return "Model file missing from the session: plugin bypassed. Restore the session backup, or fit again. "
               "The take is not affected.";
    case NState::ModelDamaged:
        return "Model file damaged (checksum does not match): plugin bypassed. The take is not affected.";
    case NState::EcoInUse: return "Full model too heavy for this machine: Eco is in use.";
    case NState::NoVariantFits:
        return "No model fits this machine's real-time budget: plugin bypassed. Use fewer instances or a smaller model.";
    case NState::EditedAfterFit: return "Edited after the fit: the scores are from the fit, not from your edit.";
    case NState::Applied: return "Applied as one undo step. Undo restores the plugin's model and controls.";
    case NState::SavedAsPreset: return "Saved as preset \"" + saved_preset_ + "\". The model is copied with its card.";
    case NState::Reloading: return "Reloading the model: a short gap in the sound.";
    }
    return {};
}

NeuralEnabled NeuralModel::enabled_for(NState s) const {
    NeuralEnabled e;
    if (running_) {
        e.stop = true;
        return e;
    }
    const bool result = outcome_ && outcome_->kind == NeuralOutcome::Kind::Report;
    e.mode = !applied_;
    e.dry_zone = mode_ == NeuralMode::Capture && base_.inputs().region_ok && !applied_;
    e.budget = e.good_enough = !applied_;
    e.best_budget = !applied_ && cfg_.gpu_available;
    e.cancel = true;
    const bool startable = can_start();
    e.match = startable && cfg_.gpu_available;
    e.start_on_cpu = startable && !cfg_.gpu_available;
    // The chain search needs only the chain flow's own inputs (spec question 9).
    e.native_only = !applied_ && (base_.inputs().region_ok && !base_.inputs().di_path.empty());
    e.keep_best = can_keep_best() && !applied_;
    e.apply = can_apply();
    e.ab = cfg_.preview_available && tone_.present;
    e.save_preset = tone_.present && !applied_ && tonematch::validate_asset(tone_.asset).empty();
    e.native_instead = !applied_ && result && e.native_only;
    e.model_choice = tone_.present && !applied_;
    (void)s;
    return e;
}

void NeuralModel::fill_modes(NeuralView& v) const {
    v.mode = mode_;
    for (NeuralMode m : {NeuralMode::Capture, NeuralMode::Isolated, NeuralMode::Mix}) {
        ModeSegment seg;
        seg.key = mode_key(m);
        seg.title = mode_title(m);
        seg.subtitle = "Up to " + tier_word(ceiling_of(m));
        seg.selected = m == mode_;
        seg.detected = detected_ && *detected_ == m;
        if (m == NeuralMode::Mix) seg.tooltip = "This is a mix. Up to Approximate.";
        v.modes.push_back(std::move(seg));
    }
    v.ceiling_sentence = ceiling_sentence(mode_);
    v.expected_line = "Expected: up to " + tier_word(ceiling_of(mode_)) + ". Measured after the fit, not promised.";
    v.show_dry = mode_ == NeuralMode::Capture;
    v.show_di = !v.show_dry;
    v.dry_text = dry_path_.empty() ? std::string("No dry file")
                                   : std::filesystem::path(dry_path_).filename().string() + "  (" +
                                         fixed(dry_length_, 1) + " s)";
    if (v.show_dry && dry_path_.empty() && base_.inputs().region_ok)
        v.dry_hint = "Paired capture needs the dry of the same take. Add it, or choose Isolated stem.";
    if (v.show_dry && alignment_checked_) {
        v.alignment_caution = !alignment_found_;
        char b[64];
        std::snprintf(b, sizeof b, "Aligned: offset %+.1f ms", alignment_ms_);
        v.alignment_text = alignment_found_ ? std::string(b) : std::string("No alignment");
    }
    if (mode_ == NeuralMode::Mix && !cfg_.ml_separation) v.separation_line = "Separation is HPSS (local): Approximate at best.";
    v.budget = budget_;
    v.budget_text = budget_line(budget_);
    if (!cfg_.gpu_available) v.best_tooltip = "Best needs a GPU (about 30 min).";
    v.good_enough = good_enough_;
}

void NeuralModel::fill_progress(NeuralView& v) const {
    const bool report = outcome_ && outcome_->kind == NeuralOutcome::Kind::Report;
    v.show_progress = running_ || report || (outcome_ && outcome_->kind == NeuralOutcome::Kind::Cancelled &&
                                             progress_.known);
    if (!v.show_progress) return;
    const analyze::TrainerProgress& p = progress_.last;
    const Phase phase = progress_.known ? phase_of(p.phase) : Phase::Baseline;
    v.phases = phase_stepper(phase, report);
    v.phase_text = phase_text(phase);
    v.progress = report ? 1.0 : (progress_.known ? progress_fraction(p) : 0.0);
    v.count_text = progress_.known ? count_text(p) : std::string();
    v.eta_text = report ? std::string() : (progress_.known ? eta_text(p) : std::string("estimating"));
    float esr = 0.0f;
    if (mode_ == NeuralMode::Capture && progress_.known && find_score(p, kScoreEsr, esr))
        v.best_esr_text = "Best ESR so far " + fixed(esr, 3);
    const float b = baseline_now(), n = neural_now();
    v.baseline_card = baseline_card(b);
    const bool beats = report ? (report_->has_model && report_->neural_score < report_->baseline_score)
                              : (progress_.known && p.beats_baseline);
    v.neural_card = neural_card(b, n, beats);
}

void NeuralModel::fill_result(NeuralView& v) {
    if (!report_) return;
    v.show_result = true;
    v.badge = make_badge(judged_.badge);
    v.kept_text = report_->kept == analyze::Kept::Neural ? "Kept: neural model" : "Kept: native chain";
    v.features = judged_.rows;
    v.below_approximate = judged_.below_approximate;
}

void NeuralModel::fill_tone(NeuralView& v) const {
    v.tone_name = tone_.present ? tone_.name : std::string();
    v.nc_tag = tone_.present && tone_.nc;
    if (v.nc_tag) v.nc_tooltip = "This model's licence is non-commercial. Check it before you use the result commercially.";
    v.edited_dots = edited_;
    v.ab_source = ab_source_;
    if (!tone_.present) v.tone_status = status_for(NState::NoModelFitted);
    else if (!cfg_.preview_available)
        v.ab_note = "A/B is not available in this build: the model cannot be rendered for listening yet.";
    if (!v.show_result && tone_.present) v.badge = make_badge(tone_.tier);
    if (plugin_status_ == PluginStatus::EcoInUse) v.plugin_info = status_for(NState::EcoInUse);
}

NeuralView NeuralModel::view() {
    sync_inputs();
    NeuralView v;
    v.base_state = base_.view().state;
    v.state = state_now();
    v.status = status_for(v.state);
    v.held = holds(v.state);
    if (v.state == NState::ModelMissing || v.state == NState::ModelDamaged || v.state == NState::NoVariantFits)
        v.plugin_warning = v.status;
    // A tone with nowhere to go: said, not left as a button that does nothing.
    if (tone_.present && !running_ && !applied_ && cfg_.free_slots < 1 && v.state != NState::ModelMissing &&
        v.state != NState::ModelDamaged) {
        v.status = not_enough_slots_text(1, static_cast<std::size_t>(cfg_.free_slots));
        v.held = true;
    }
    v.confirm_cpu = v.state == NState::GpuUnavailable;
    fill_modes(v);
    fill_progress(v);
    fill_result(v);
    fill_tone(v);
    v.enabled = enabled_for(v.state);
    return v;
}

}  // namespace sonora::ui_tone_match
