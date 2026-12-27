// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_master_assistant/master_model.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "sonora/ui_master_assistant/master_format.h"
#include "sonora/ui_tone_match/tone_match_chain.h"

namespace sonora::ui_master {

using namespace sonora::analyze;

namespace {

double snap(double v, double step) { return std::round(v / step) * step; }

// Not drawn as controls: the search fixes them (spec 3.2 "read-only"), and
// the ceiling is the destination's. They stay visible on the card and, after
// Apply, in the insert panel.
bool read_only_param(const std::string& id) {
    static const char* const kFixed[] = {"ceiling",   "target_lufs", "auto_level", "latency",    "comp_ratio",
                                         "comp_attack", "comp_release", "comp_mix", "sat_drive", "width",
                                         "width_mid",  "width_high"};
    return std::any_of(std::begin(kFixed), std::end(kFixed), [&](const char* k) { return id == k; });
}

}  // namespace

MasterModel::MasterModel(Config config) : cfg_(std::move(config)) {}

void MasterModel::drop_result() {
    result_.reset();
    report_ = {};
    edited_.clear();
    applied_ = false;
    ab_after_ = false;
    progress_ = {};
}

// --- inputs ---------------------------------------------------------------

void MasterModel::set_source(ui_tone_match::ReferenceInfo info) {
    if (running_) return;
    src_ = std::move(info);
    have_src_ = true;
    region_start_ = region_end_ = 0.0;
    held_text_.clear();
    drop_result();
}

void MasterModel::clear_source() {
    if (running_) return;
    src_ = {};
    have_src_ = false;
    drop_result();
}

void MasterModel::set_destination(MasterDestination d) {
    if (running_) return;
    const LoudnessTarget keep = target_;
    target_ = destination_target(d);
    if (d == MasterDestination::Custom) {
        target_.lufs = keep.lufs;
        target_.ceiling_dbtp = keep.ceiling_dbtp;
    }
    held_text_.clear();
    drop_result();
}

bool MasterModel::set_custom(double lufs, double ceiling_dbtp) {
    if (running_) return false;
    LoudnessTarget t{MasterDestination::Custom, snap(lufs, 0.5), snap(ceiling_dbtp, 0.1)};
    std::string why;
    if (!loudness_target_valid(t, why)) {
        held_text_ = "Custom target: -30.0 to -6.0 LUFS and -3.0 to -0.1 dBTP.";
        return false;
    }
    target_ = t;
    held_text_.clear();
    drop_result();
    return true;
}

void MasterModel::set_scope_region(bool region) {
    if (running_ || scope_region_ == region) return;
    scope_region_ = region;
    drop_result();
}

void MasterModel::set_region(double start_s, double end_s) {
    if (running_) return;
    region_start_ = start_s;
    region_end_ = end_s;
    drop_result();
}

void MasterModel::set_curve_reference(bool reference) {
    if (running_ || curve_reference_ == reference) return;
    curve_reference_ = reference;
    drop_result();
}

void MasterModel::set_reference(ui_tone_match::ReferenceInfo info) {
    if (running_) return;
    ref_ = std::move(info);
    have_ref_ = true;
    curve_reference_ = true;
    drop_result();
}

void MasterModel::set_low_end(analyze::MasterLowEnd low_end) {
    if (running_ || (low_end_ && *low_end_ == low_end)) return;
    low_end_ = low_end;
    drop_result();
}

analyze::MasterLowEnd MasterModel::low_end() const {
    if (low_end_) return *low_end_;
    return curve_reference_ && have_ref_ ? analyze::MasterLowEnd::Curve : analyze::MasterLowEnd::Keep;
}

// --- running --------------------------------------------------------------

bool MasterModel::source_silent() const {
    return src_.length_s <= 0.0 || ui_tone_match::region_is_silent(src_, 0.0, src_.length_s);
}

bool MasterModel::region_valid() const {
    return region_end_ > region_start_ && region_start_ >= 0.0 && region_end_ <= src_.length_s + 1e-6 &&
           !ui_tone_match::region_is_silent(src_, region_start_, region_end_);
}

State MasterModel::input_state() const {
    if (!have_src_) return State::NoSource;
    if (!src_.ok || source_silent()) return State::NoAudio;
    if (scope_region_ && !region_valid()) return State::NoRegion;
    if (curve_reference_ && have_ref_) {
        if (!ref_.ok) return State::RefUnreadable;
        if (ref_.length_s < kReferenceMinSeconds) return State::RefTooShort;
    }
    if (curve_reference_ && !have_ref_) return State::NoReference;
    return State::Empty;
}

bool MasterModel::can_analyse() const {
    const State s = input_state();
    return !running_ && !applied_ && (s == State::Empty || s == State::NoReference);
}

bool MasterModel::make_request(MasterRequest& out) const {
    if (!can_analyse()) return false;
    MasterRequest r;
    r.mix_path = src_.path;
    r.target = target_;
    if (curve_reference_ && have_ref_) r.curve_path = ref_.path;
    if (low_end_) r.low_end = analyze::master_low_end_name(*low_end_);
    r.have_region = scope_region_;
    r.region_start_s = region_start_;
    r.region_end_s = region_end_;
    out = std::move(r);
    return true;
}

void MasterModel::begin_run() {
    drop_result();
    running_ = true;
}

void MasterModel::on_progress(const RunProgress& p) {
    if (running_ && p.known) progress_ = p;
}

void MasterModel::finish(const RunOutcome& outcome) {
    running_ = false;
    result_ = outcome;
    if (outcome.kind == RunOutcome::Kind::Report) report_ = outcome.report;
}

// --- the result -----------------------------------------------------------

bool MasterModel::chain_state(State s) const {
    return s == State::Matched || s == State::PartlyMatched || s == State::BudgetReached ||
           s == State::CrestLimit || s == State::Edited;
}

State MasterModel::result_state() const {
    switch (result_->kind) {
    case RunOutcome::Kind::Cancelled: return State::Cancelled;
    case RunOutcome::Kind::Interrupted: return State::Interrupted;
    case RunOutcome::Kind::Failed: return State::Error;
    case RunOutcome::Kind::Report: break;
    }
    const MasterReport& r = result_->report;
    if (r.fix_in_mix) return fix_reasons(r.before).empty() ? State::AlreadyDense : State::FixInMix;
    bool loudness_off = false, crest_ok = true, any_off = false;
    for (const auto& x : r.proposal.residuals) {
        any_off = any_off || x.verdict != Verdict::Green;
        if (x.value == "integrated_lufs" && x.verdict != Verdict::Green) loudness_off = true;
        if (x.value == "crest_loss" && x.verdict != Verdict::Green) crest_ok = false;
    }
    if (loudness_off && crest_ok && loudness_shortfall_lu(r) > 0.0) return State::CrestLimit;
    if (r.stopped_at_budget) return State::BudgetReached;
    return any_off ? State::PartlyMatched : State::Matched;
}

State MasterModel::state() const {
    if (running_) return State::Analysing;
    if (applied_) return State::Applied;
    if (result_) {
        const State s = result_state();
        return (!edited_.empty() && chain_state(s)) ? State::Edited : s;
    }
    return input_state();
}

bool MasterModel::edit_param(std::size_t step, const std::string& param_id, double value) {
    if (!has_result() || running_ || applied_ || step >= report_.proposal.steps.size()) return false;
    for (auto& p : report_.proposal.steps[step].params)
        if (p.id == param_id) {
            p.value = value;
            const std::string key = edit_key(step, param_id);
            if (std::find(edited_.begin(), edited_.end(), key) == edited_.end()) edited_.push_back(key);
            return true;
        }
    return false;
}

std::vector<ui_tone_match::CellSection> MasterModel::sections(std::size_t step) const {
    std::vector<ui_tone_match::CellSection> out;
    if (!has_result() || step >= report_.proposal.steps.size() || !cfg_.describe) return out;
    const ProposalStep& s = report_.proposal.steps[step];
    for (const ProposalParam& p : s.params) {
        if (read_only_param(p.id)) continue;
        ui_tone_match::CellParam cell;
        if (!cfg_.describe(s.plugin_id, p.id, cell)) continue;
        cell.key = p.id;
        cell.value = p.value;
        // An eq's four bells are four sections; any other plugin has one.
        std::string group;
        if (s.plugin_id == "eq" && p.id.rfind("bell", 0) == 0 && p.id.size() > 5)
            group = std::string("Bell ") + p.id[4];
        auto it = std::find_if(out.begin(), out.end(), [&](const auto& g) { return g.name == group; });
        if (it == out.end()) {
            out.push_back({group, {}});
            it = out.end() - 1;
        }
        it->params.push_back(std::move(cell));
    }
    return out;
}

void MasterModel::mark_applied() {
    if (chain_state(state())) applied_ = true;
}

void MasterModel::set_ab_after(bool after) {
    if (cfg_.ab_preview && chain_state(state())) ab_after_ = after;
}

}  // namespace sonora::ui_master
