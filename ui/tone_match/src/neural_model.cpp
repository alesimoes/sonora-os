// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_tone_match/neural_model.h"

#include <algorithm>
#include <cstdio>

namespace sonora::ui_tone_match {

NeuralModel::NeuralModel(const ToneMatchModel& base, NeuralConfig config) : base_(base), cfg_(config) {}

void NeuralModel::set_gpu_available(bool gpu) {
    cfg_.gpu_available = gpu;
    if (!gpu && budget_ == Budget::Best) budget_ = Budget::Fast;  // Best needs a GPU (spec question 11)
}

void NeuralModel::drop_result() {
    outcome_.reset();
    report_.reset();
    judged_ = {};
    progress_ = {};
    seen_baseline_ = seen_neural_ = -1.0f;
    applied_ = false;
    saved_preset_.clear();
    if (tone_.from_fit) {
        tone_ = {};
        values_ = tone_defaults();
        edited_ = false;
    }
}

// Everything a result was made from. The reference and region are the chain
// flow's; the dry and the mode are this flow's.
void NeuralModel::sync_inputs() {
    const ToneMatchModel::Inputs in = base_.inputs();
    char region[64];
    std::snprintf(region, sizeof region, "%.3f:%.3f", in.region_start_s, in.region_end_s);
    const std::string key = in.reference_path + "|" + region + "|" + in.di_path + "|" + dry_path_ + "|" +
                            std::to_string(static_cast<int>(mode_));
    if (key == inputs_key_) return;
    // While a fit runs the key stays: a result is for the inputs it started
    // with, and one that arrives after they changed is dropped, never shown.
    if (running_) return;
    inputs_key_ = key;
    drop_result();
}

void NeuralModel::set_mode(NeuralMode m) {
    if (running_) return;
    mode_ = m;
    saved_preset_.clear();
}

void NeuralModel::set_dry(const std::string& path, double length_s) {
    if (running_) return;
    dry_path_ = path;
    dry_length_ = length_s;
    alignment_checked_ = false;
    if (!path.empty()) mode_ = NeuralMode::Capture;
}

void NeuralModel::clear_dry() { set_dry({}, 0.0); }

void NeuralModel::set_alignment(bool found, double offset_ms) {
    alignment_checked_ = true;
    alignment_found_ = found;
    alignment_ms_ = offset_ms;
}

void NeuralModel::set_budget(Budget b) {
    if (running_) return;
    budget_ = (b == Budget::Best && !cfg_.gpu_available) ? Budget::Fast : b;
}

bool NeuralModel::capture_inputs_ready() const { return base_.inputs().region_ok && !dry_path_.empty(); }

// The inputs the chosen mode needs: Capture the reference and the dry; the
// others the reference and the DI (the chain flow's Ready).
bool NeuralModel::inputs_ready() const {
    if (mode_ == NeuralMode::Capture) return capture_inputs_ready();
    const ToneMatchModel::Inputs in = base_.inputs();
    return in.region_ok && !in.di_path.empty();
}

bool NeuralModel::can_start() const {
    // A report is replaced only by changing an input; a cancelled, failed or
    // interrupted run may be tried again.
    const bool open = !outcome_ || outcome_->kind != NeuralOutcome::Kind::Report;
    // A dry that does not line up with the reference cannot be fitted: Match
    // stays off and the held notice says why, never a fit that is wrong.
    const bool misaligned = mode_ == NeuralMode::Capture && alignment_checked_ && !alignment_found_;
    return !running_ && !applied_ && inputs_ready() && !misaligned && base_models_ > 0 && open;
}

bool NeuralModel::make_request(NeuralRequest& out, const std::string& session_dir) const {
    if (!can_start() || session_dir.empty()) return false;
    const ToneMatchModel::Inputs in = base_.inputs();
    out.reference_path = in.reference_path;
    out.di_path = mode_ == NeuralMode::Capture ? std::string() : in.di_path;
    out.dry_path = mode_ == NeuralMode::Capture ? dry_path_ : std::string();
    out.region_start_s = in.region_start_s;
    out.region_end_s = in.region_end_s;
    out.mode = mode_;
    out.mode_auto = false;
    out.budget = budget_;
    out.good_enough = good_enough_;
    out.session_dir = session_dir;
    return true;
}

void NeuralModel::begin_run(bool on_cpu) {
    if (!can_start()) return;
    sync_inputs();  // the result about to come is made from these inputs
    drop_result();
    running_ = true;
    on_cpu_ = on_cpu;
}

void NeuralModel::on_progress(const NeuralProgress& p) {
    if (!running_) return;
    progress_ = p;
    if (!p.known) return;
    float s = 0.0f;
    if (find_score(p.last, kScoreBaseline, s)) seen_baseline_ = s;
    if (find_score(p.last, kScoreNeural, s)) seen_neural_ = s;
}

void NeuralModel::take_tone_from_report() {
    if (!report_ || !report_->has_model || report_->kept != analyze::Kept::Neural) return;
    if (!tonematch::validate_asset(report_->model).empty()) return;
    tone_ = {};
    tone_.present = true;
    tone_.asset = report_->model;
    tone_.tier = judged_.badge;
    tone_.mode = mode_of(report_->mode);
    tone_.from_fit = true;
    values_ = tone_defaults();
    edited_ = false;
}

void NeuralModel::finish(const NeuralOutcome& o) {
    if (!running_) return;
    running_ = false;
    outcome_ = o;
    if (o.has_report) {
        report_ = o.report;
        judged_ = judge_features(o.report);
    }
    if (o.kind == NeuralOutcome::Kind::Report) take_tone_from_report();
}

bool NeuralModel::can_keep_best() const {
    return outcome_ && outcome_->kind == NeuralOutcome::Kind::Cancelled && report_ && report_->has_model &&
           report_->kept == analyze::Kept::Neural && report_->neural_score < report_->baseline_score &&
           tonematch::validate_asset(report_->model).empty();
}

void NeuralModel::set_tone_details(const std::string& name, bool nc) {
    if (!tone_.present) return;
    tone_.name = name;
    tone_.nc = nc;
}

void NeuralModel::open_tone(const ToneInfo& info) {
    if (running_) return;
    drop_result();
    tone_ = info;
    tone_.present = true;
    tone_.from_fit = false;
    values_ = tone_defaults();
    edited_ = false;
    plugin_status_ = PluginStatus::Ok;
}

bool NeuralModel::edit_value(const std::string& id, double value) {
    if (!tone_.present || running_ || applied_ || !tone_clamp(id, value)) return false;
    const int i = tone_index(id);
    values_[static_cast<std::size_t>(i)] = static_cast<float>(value);
    edited_ = values_ != tone_defaults();
    saved_preset_.clear();
    return true;
}

void NeuralModel::set_ab_source(int source) {
    if (cfg_.preview_available && tone_.present) ab_source_ = std::clamp(source, 0, 2);
}

bool NeuralModel::can_apply() const {
    return tone_.present && !running_ && !applied_ && cfg_.free_slots >= 1 &&
           plugin_status_ != PluginStatus::ModelMissing && plugin_status_ != PluginStatus::ModelDamaged &&
           plugin_status_ != PluginStatus::NoVariantFits;
}

void NeuralModel::mark_applied() {
    if (!can_apply() && !can_keep_best()) return;
    applied_ = true;
    saved_preset_.clear();
}

void NeuralModel::mark_saved_preset(const std::string& name) { saved_preset_ = name; }

void NeuralModel::begin_reload() {
    if (tone_.present) reloading_ = true;
}

float NeuralModel::baseline_now() const {
    if (report_) return report_->baseline_score;
    return seen_baseline_;
}

float NeuralModel::neural_now() const {
    if (report_) return report_->has_model ? report_->neural_score : -1.0f;
    return seen_neural_;
}

}  // namespace sonora::ui_tone_match
