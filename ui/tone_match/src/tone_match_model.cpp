// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_tone_match/tone_match_model.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>

#include "sonora/ui_tone_match/tone_match_apply.h"
#include "sonora/ui_tone_match/tone_match_meters.h"

namespace sonora::ui_tone_match {

namespace {

constexpr double kMinS = analyze::kTonematchRegionMinS;
constexpr double kMaxS = analyze::kTonematchRegionMaxS;
constexpr double kAnalysisRate = 48000.0;

std::string fmt(const char* f, double a) {
    char b[160];
    std::snprintf(b, sizeof b, f, a);
    return b;
}

std::string plural(int n, const char* one, const char* many) {
    return std::to_string(n) + " " + (n == 1 ? one : many);
}

bool is_report(const std::optional<RunOutcome>& r) {
    return r && r->kind == RunOutcome::Kind::Report;
}

}  // namespace

ToneMatchModel::ToneMatchModel(Config config) : cfg_(std::move(config)) {
    // ML replaces HPSS when it is installed (spec 9, question 3).
    backend_ml_ = cfg_.ml_installed;
}

void ToneMatchModel::set_free_slots(int n) { cfg_.free_slots = n < 0 ? 0 : n; }

void ToneMatchModel::set_ml_installed(bool installed) { cfg_.ml_installed = installed; }

void ToneMatchModel::drop_result() {
    result_.reset();
    proposal_ = {};
    edited_.clear();
    applied_ = false;
    ab_mine_ = false;
    progress_ = {};
    preview_ = {};
}

void ToneMatchModel::load_reference(ReferenceInfo info) {
    if (running_) return;
    drop_result();
    ref_ = std::move(info);
    have_ref_ = true;
    region_confirmed_ = false;
    region_start_ = region_end_ = 0.0;
    if (ref_.ok && ref_.length_s >= kMinS) suggest_region();
}

void ToneMatchModel::clear_reference() {
    if (running_) return;
    drop_result();
    ref_ = {};
    have_ref_ = false;
    region_confirmed_ = false;
    region_start_ = region_end_ = 0.0;
}

bool ToneMatchModel::region_ready() const { return have_ref_ && ref_.ok && ref_.length_s >= kMinS; }

void ToneMatchModel::suggest_region() {
    if (!region_ready() || running_) return;
    drop_result();
    const double len = std::min(kSuggestSeconds, ref_.length_s);
    region_start_ = std::min(suggest_region_start(ref_, len), ref_.length_s - len);
    region_end_ = region_start_ + len;
    region_confirmed_ = false;
}

void ToneMatchModel::use_region() {
    if (!region_ready() || running_ || region_end_ <= region_start_) return;
    region_confirmed_ = true;
}

void ToneMatchModel::drag_start(double s) {
    if (!region_ready() || running_) return;
    drop_result();
    region_start_ = std::clamp(s, std::max(0.0, region_end_ - kMaxS), region_end_ - kMinS);
    region_confirmed_ = true;
}

void ToneMatchModel::drag_end(double e) {
    if (!region_ready() || running_) return;
    drop_result();
    region_end_ = std::clamp(e, region_start_ + kMinS, std::min(region_start_ + kMaxS, ref_.length_s));
    region_confirmed_ = true;
}

void ToneMatchModel::set_di(const std::string& path, double length_s) {
    if (running_) return;
    drop_result();
    di_path_ = path;
    di_length_ = length_s;
}

void ToneMatchModel::clear_di() { set_di({}, 0.0); }

bool ToneMatchModel::set_class(analyze::InstrumentClass c) {
    // Kick and snare have profiles now (tonematch-drum, ADR-0325), but this
    // window runs the guitar pass, which would judge a drum on pitch. The drum
    // window is a later slice; until then it stays refused here.
    if (c != analyze::InstrumentClass::Guitar) return false;
    analyze::InstrumentProfile p;
    std::string why;
    if (!analyze::instrument_profile(c, p, why)) return false;
    if (running_) return false;
    drop_result();
    cls_ = c;
    cfg_.profile = std::move(p);
    return true;
}

void ToneMatchModel::set_isolation_on(bool on) {
    if (running_) return;
    drop_result();
    isolation_on_ = on;
}

void ToneMatchModel::set_backend_ml(bool ml) {
    if (running_) return;
    drop_result();
    backend_ml_ = ml;
}

bool ToneMatchModel::backend_missing() const { return isolation_on_ && backend_ml_ && !cfg_.ml_installed; }

State ToneMatchModel::state() const {
    if (applied_) return State::Applied;
    if (running_) return State::Analysing;
    if (result_) {
        switch (result_->kind) {
        case RunOutcome::Kind::Cancelled: return State::Cancelled;
        case RunOutcome::Kind::Interrupted: return State::Interrupted;
        case RunOutcome::Kind::Failed: return State::Error;
        case RunOutcome::Kind::Report: break;
        }
        if (cfg_.free_slots < static_cast<int>(proposal_.steps.size())) return State::NotEnoughSlots;
        if (!edited_.empty()) return State::Edited;
        if (result_->report.stopped_at_budget) return State::BudgetReached;
        if (!result_->report.captures_installed) return State::NoCaptures;
        const auto meters = build_meters(proposal_.residuals, false, false);
        return count_within(meters) == kMeterCount ? State::Matched : State::PartlyMatched;
    }
    return input_state();
}

State ToneMatchModel::input_state() const {
    if (!have_ref_) return State::Empty;
    if (!ref_.ok) return State::RefInvalid;
    if (ref_.length_s < kMinS) return State::RefTooShort;
    if (!region_confirmed_) return State::NoRegion;
    if (region_is_silent(ref_, region_start_, region_end_)) return State::RegionSilent;
    if (backend_missing()) return State::NoModel;
    if (di_path_.empty()) return State::NoDi;
    return State::Ready;
}

ToneMatchModel::Inputs ToneMatchModel::inputs() const {
    Inputs in;
    in.region_ok = region_ready() && region_confirmed_ && !region_is_silent(ref_, region_start_, region_end_);
    in.reference_path = have_ref_ ? ref_.path : std::string();
    in.region_start_s = region_start_;
    in.region_end_s = region_end_;
    in.di_path = di_path_;
    in.di_length_s = di_length_;
    in.sample_rate = have_ref_ ? ref_.sample_rate : 0.0;
    return in;
}

bool ToneMatchModel::can_match() const {
    // The inputs decide: a cancelled or failed run may be tried again, a
    // result is replaced only by changing an input.
    return !running_ && !applied_ && !is_report(result_) && input_state() == State::Ready;
}

bool ToneMatchModel::make_request(ToneMatchRequest& out) const {
    if (!can_match()) return false;
    out.reference_path = ref_.path;
    out.di_path = di_path_;
    out.region_start_s = region_start_;
    out.region_end_s = region_end_;
    out.cls = cls_;
    out.isolate = !isolation_on_ ? analyze::IsolateMode::None
                                 : (backend_ml_ ? analyze::IsolateMode::Ml : analyze::IsolateMode::Hpss);
    return true;
}

void ToneMatchModel::begin_run() {
    if (!can_match()) return;
    drop_result();
    running_ = true;
}

void ToneMatchModel::on_progress(const RunProgress& p) {
    if (running_) progress_ = p;
}

void ToneMatchModel::finish(const RunOutcome& outcome) {
    if (!running_) return;
    running_ = false;
    result_ = outcome;
    if (outcome.kind == RunOutcome::Kind::Report) proposal_ = outcome.report.proposal;
    edited_.clear();
}

bool ToneMatchModel::edit_param(std::size_t step, const std::string& id, double value) {
    if (!is_report(result_) || running_ || applied_ || step >= proposal_.steps.size()) return false;
    for (auto& q : proposal_.steps[step].params) {
        if (q.id != id) continue;
        for (const auto& sp : cfg_.profile.params)
            if (sp.plugin_id == proposal_.steps[step].plugin_id && sp.param_id == id)
                value = std::clamp(value, sp.min, sp.max);
        if (q.value == value) return true;
        q.value = value;
        const std::string key = edit_key(step, id);
        if (std::find(edited_.begin(), edited_.end(), key) == edited_.end()) edited_.push_back(key);
        return true;
    }
    return false;
}

void ToneMatchModel::mark_applied() {
    if (is_report(result_) && !running_) applied_ = true;
}

void ToneMatchModel::set_ab_mine(bool mine) {
    if (is_report(result_) && cfg_.preview_available) ab_mine_ = mine;
}

void ToneMatchModel::set_preview(const PreviewLoudness& p) { preview_ = p; }

std::vector<CellSection> ToneMatchModel::sections(std::size_t step) const {
    return build_sections(proposal_, step, cfg_.profile);
}

std::string ToneMatchModel::gain_text() const {
    if (!preview_.ok) return {};
    const double d = preview_.reference_lufs - preview_.mine_lufs;  // what Mine needs to match
    std::string t = "Matched to reference: " + fmt("%+.1f dB", std::fabs(d) < 0.05 ? 0.0 : d);
    if (d < -0.05) t += " (reference raised by " + fmt("%.1f dB", -d) + ")";
    return t;
}

Enabled ToneMatchModel::enabled_for(State s) const {
    Enabled e;
    const bool result = s == State::Matched || s == State::PartlyMatched || s == State::BudgetReached ||
                        s == State::NoCaptures || s == State::Edited || s == State::NotEnoughSlots;
    if (s == State::Analysing) {
        e.stop = true;
        return e;
    }
    if (s == State::Applied) {
        e.open_insert_panel = e.close = true;
        return e;
    }
    e.cancel = true;
    e.choose_file = true;
    e.class_select = true;
    const bool ref_ok = have_ref_ && ref_.ok && ref_.length_s >= kMinS;
    if (ref_ok) {
        e.handles = e.suggest = true;
        e.isolation = e.backend = true;
        e.use_region = !region_confirmed_;
    }
    if (ref_ok && region_confirmed_ && s != State::RegionSilent) {
        e.choose_di = true;
        e.record_di = cfg_.record_di_available;
    }
    if (s == State::RefInvalid || s == State::RefTooShort || s == State::Empty) e.isolation = e.backend = false;
    if (s == State::RegionSilent) e.isolation = e.backend = false;
    e.match = s == State::Ready || s == State::Cancelled || s == State::Interrupted || s == State::Error
                  ? can_match()
                  : false;
    e.ab = result && cfg_.preview_available;
    e.apply = result && s != State::NotEnoughSlots;
    return e;
}

std::string ToneMatchModel::status_for(State s, const View& v) const {
    const int n_not = count_not_within(v.meters);
    const int n_none = kMeterCount - count_within(v.meters) - n_not;
    switch (s) {
    case State::Empty: return "Drop a reference audio file here, or choose a file.";
    case State::RefInvalid: return "This file cannot be read as audio.";
    case State::RefTooShort: return "The file is shorter than 5 s.";
    case State::NoRegion: return "Mark 5 to 30 s where the guitar is exposed.";
    case State::RegionSilent: return "The region has no signal. Mark another region.";
    case State::NoDi:
        return "Record a DI take of " + fmt("%.1f", region_end_ - region_start_) + " s on this track first.";
    case State::NoModel: return "ml stem model not installed. Choose HPSS (local) to continue.";
    case State::Ready:
        if (have_ref_ && ref_.ok && std::fabs(ref_.sample_rate - kAnalysisRate) > 0.5)
            return "Analysed at 48 kHz: the file is converted for the analysis.";
        return "Ready. Match runs offline; no network.";
    case State::Analysing: return "Searching. The best chain so far is shown.";
    case State::Matched: return "Matched: every feature within tolerance.";
    case State::PartlyMatched:
        if (n_not > 0)
            return "Partly matched: " + plural(n_not, "feature", "features") +
                   " beyond tolerance. Residuals show what the chain cannot reach.";
        return "Partly matched: " + plural(n_none, "feature", "features") +
               " could not be measured. Residuals show what the chain cannot reach.";
    case State::BudgetReached:
        return "Stopped at budget: " + std::to_string(result_->report.evaluations) + " of " +
               std::to_string(result_->report.budget) + " evaluations. Best chain found; not converged.";
    case State::NoCaptures: return "no captures installed: distortion is matched by the saturator only.";
    case State::Cancelled: return "Search stopped. No chain kept. The DI take stays on the track.";
    case State::Interrupted:
        return "Search interrupted: the analyzer stopped before it wrote a report. No chain kept.";
    case State::Error: return "Match failed: " + result_->message;
    case State::Edited:
        return "Edited after the match: the residuals are from the search, not from your edit.";
    case State::NotEnoughSlots:
        return not_enough_slots_text(proposal_.steps.size(), static_cast<std::size_t>(cfg_.free_slots));
    case State::Applied: return "Applied as one undo step. Undo restores the track's inserts.";
    }
    return {};
}

View ToneMatchModel::view() const {
    View v;
    v.state = state();
    v.reference_name = have_ref_ ? ref_.name : std::string();
    v.length_s = have_ref_ ? ref_.length_s : 0.0;
    v.region_confirmed = region_confirmed_;
    v.region_suggested = region_ready() && !region_confirmed_;
    v.region_start_s = region_start_;
    v.region_end_s = region_end_;
    if (region_ready())
        v.region_text = "Region " + fmt("%.1f", region_end_ - region_start_) + " s  (" + fmt("%.1f", region_start_) +
                        " to " + fmt("%.1f", region_end_) + " s)";
    v.di_text = di_path_.empty() ? std::string("No DI take")
                                 : std::filesystem::path(di_path_).filename().string() + "  (" +
                                       fmt("%.1f", di_length_) + " s)";
    v.isolation_on = isolation_on_;
    v.backend_ml = backend_ml_;
    v.ml_available = cfg_.ml_installed;
    v.backend_text = backend_ml_ ? "ML stem model" : "HPSS (local)";
    v.backend_marked = backend_missing();
    v.kick_snare_tooltip = "Kick and snare arrive with ADR-0311.";

    const bool report = is_report(result_);
    v.chain_title = running_ ? "PROPOSED CHAIN - best so far" : "PROPOSED CHAIN";
    if (running_ || (result_ && result_->kind == RunOutcome::Kind::Cancelled)) {
        v.show_progress = progress_.known;
        v.evaluation = progress_.evaluation;
        v.budget = progress_.budget;
    } else if (report) {
        v.show_progress = true;
        v.evaluation = result_->report.evaluations;
        v.budget = result_->report.budget;
    }
    if (v.show_progress)
        v.progress_text = "Evaluations " + std::to_string(v.evaluation) + " / " + std::to_string(v.budget);

    if (report) {
        v.meters = build_meters(proposal_.residuals, false, !edited_.empty());
        v.cards = build_cards(proposal_, result_->report.captures_installed, edited_, cfg_.nc);
    } else {
        v.meters = build_meters(running_ ? progress_.best : std::vector<analyze::FeatureResidual>(), running_, false);
    }
    v.within_count = count_within(v.meters);
    for (const auto& c : v.cards) v.any_nc_tag = v.any_nc_tag || c.nc_tag;
    if (report && result_->report.isolate == analyze::IsolateMode::Ml && cfg_.nc && cfg_.nc("isolation", "ml"))
        v.any_nc_tag = true;

    v.ab_mine = ab_mine_;
    v.gain_text = report ? gain_text() : std::string();
    if (report && !cfg_.preview_available)
        v.ab_note = "A/B is not available in this build: the chain cannot be rendered for listening yet.";

    v.enabled = enabled_for(v.state);
    v.status = status_for(v.state, v);
    v.held = v.state == State::RefInvalid || v.state == State::RefTooShort || v.state == State::RegionSilent ||
             v.state == State::NoModel || v.state == State::Interrupted || v.state == State::Error ||
             v.state == State::NotEnoughSlots;
    return v;
}

}  // namespace sonora::ui_tone_match
