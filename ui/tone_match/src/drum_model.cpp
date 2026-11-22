// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_tone_match/drum_model.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>

#include "sonora/ui_tone_match/drum_chain.h"
#include "sonora/ui_tone_match/drum_meters.h"
#include "sonora/ui_tone_match/neural_features.h"
#include "sonora/ui_tone_match/tone_match_apply.h"
#include "sonora/ui_tone_match/tone_match_meters.h"

namespace sonora::ui_tone_match {

namespace {

constexpr double kAnalysisRate = 48000.0;

std::string fmt(const char* f, double a) {
    char b[160];
    std::snprintf(b, sizeof b, f, a);
    return b;
}

std::string plural(int n, const char* one, const char* many) {
    return std::to_string(n) + " " + (n == 1 ? one : many);
}

std::string cap(std::string s) {
    if (!s.empty()) s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
    return s;
}

const char* class_word(analyze::InstrumentClass c) { return c == analyze::InstrumentClass::Snare ? "snare" : "kick"; }

}  // namespace

const char* drum_state_name(DrumState s) noexcept {
    static const char* const names[] = {"empty",   "ref_invalid", "ref_too_short", "no_region",     "region_silent",
                                        "no_source", "no_model",   "ready",         "searching",     "matched",
                                        "partly_matched", "budget_reached", "not_reached", "too_few_hits",
                                        "cancelled", "interrupted", "error",        "edited",        "not_enough_slots",
                                        "applied"};
    return names[static_cast<int>(s)];
}

DrumModel::DrumModel(const ToneMatchModel& base, DrumConfig config) : base_(base), cfg_(config) {
    std::string why;
    if (!analyze::instrument_profile(cfg_.cls, profile_, why)) {
        cfg_.cls = analyze::InstrumentClass::Kick;
        analyze::instrument_profile(cfg_.cls, profile_, why);
    }
    inputs_key_ = inputs_key();
}

std::string DrumModel::inputs_key() const {
    const auto in = base_.inputs();
    const View v = base_.view();
    return in.reference_path + "|" + fmt("%.3f", in.region_start_s) + "|" + fmt("%.3f", in.region_end_s) + "|" +
           in.di_path + "|" + class_word(cfg_.cls) + "|" + (force_mix_ ? "m" : "a") + (v.isolation_on ? "i" : "n") +
           (v.backend_ml ? "l" : "h");
}

void DrumModel::drop_result() {
    outcome_.reset();
    proposal_ = {};
    edited_.clear();
    applied_ = false;
    progress_ = {};
}

// A result belongs to the inputs it was made from.
void DrumModel::sync_inputs() {
    const std::string key = inputs_key();
    if (key == inputs_key_) return;
    inputs_key_ = key;
    if (!running_) drop_result();
}

bool DrumModel::set_class(analyze::InstrumentClass c) {
    if (running_ || c == analyze::InstrumentClass::Guitar) return false;
    analyze::InstrumentProfile p;
    std::string why;
    if (!analyze::instrument_profile(c, p, why)) return false;
    drop_result();
    cfg_.cls = c;
    profile_ = std::move(p);
    inputs_key_ = inputs_key();
    return true;
}

void DrumModel::set_force_mix(bool on) {
    if (running_) return;
    drop_result();
    force_mix_ = on;
    inputs_key_ = inputs_key();
}

bool DrumModel::can_match() {
    sync_inputs();
    return !running_ && !applied_ && !report_ready() && input_state() == DrumState::Ready;
}

bool DrumModel::make_request(DrumRequest& out) {
    if (!can_match()) return false;
    const auto in = base_.inputs();
    const View v = base_.view();
    out.reference_path = in.reference_path;
    out.track_path = in.di_path;
    out.region_start_s = in.region_start_s;
    out.region_end_s = in.region_end_s;
    out.cls = cfg_.cls;
    out.force_mix = force_mix_;
    out.force_isolated = !v.isolation_on && !force_mix_;
    out.isolate = !v.isolation_on ? analyze::IsolateMode::None
                                  : (v.backend_ml ? analyze::IsolateMode::Ml : analyze::IsolateMode::Hpss);
    out.budget = best_budget_ ? analyze::FitBudget::Best : analyze::FitBudget::Fast;
    out.good_enough = good_enough_;
    return true;
}

void DrumModel::begin_run() {
    if (!can_match()) return;
    drop_result();
    running_ = true;
}

void DrumModel::on_progress(const DrumProgress& p) {
    if (running_) progress_ = p;
}

void DrumModel::finish(const DrumOutcome& o) {
    if (!running_) return;
    running_ = false;
    outcome_ = o;
    if (o.kind == DrumOutcome::Kind::Report) proposal_ = o.result.chain;
    edited_.clear();
    inputs_key_ = inputs_key();
}

bool DrumModel::has_result() {
    sync_inputs();
    return report_ready();
}

bool DrumModel::edit_param(std::size_t step, const std::string& id, double value) {
    sync_inputs();
    if (!report_ready() || running_ || applied_ || step >= proposal_.steps.size()) return false;
    auto& s = proposal_.steps[step];
    for (auto& q : s.params) {
        if (q.id != id) continue;
        for (const auto& sp : profile_.params)
            if (sp.plugin_id == s.plugin_id && sp.param_id == id) value = std::clamp(value, sp.min, sp.max);
        if (q.value == value) return true;
        q.value = value;
        const std::string key = edit_key(step, id);
        if (std::find(edited_.begin(), edited_.end(), key) == edited_.end()) edited_.push_back(key);
        return true;
    }
    return false;
}

std::vector<CellSection> DrumModel::sections(std::size_t step) const {
    return build_sections(proposal_, step, profile_);
}

void DrumModel::mark_applied() {
    if (report_ready() && !running_) applied_ = true;
}

bool DrumModel::can_apply() {
    const DrumState s = state_now();
    return report_ready() && s != DrumState::NotEnoughSlots && s != DrumState::Applied && !running_;
}

DrumState DrumModel::input_state() const {
    switch (base_.state()) {
    case State::Empty: return DrumState::Empty;
    case State::RefInvalid: return DrumState::RefInvalid;
    case State::RefTooShort: return DrumState::RefTooShort;
    case State::NoRegion: return DrumState::NoRegion;
    case State::RegionSilent: return DrumState::RegionSilent;
    case State::NoModel: return DrumState::NoModel;
    case State::NoDi: return DrumState::NoSource;
    default: break;
    }
    return DrumState::Ready;
}

std::vector<MeterView> DrumModel::meters_now() const {
    if (report_ready()) return build_drum_meters(cfg_.cls, proposal_.residuals, false, !edited_.empty());
    return build_drum_meters(cfg_.cls, running_ ? progress_.best : std::vector<analyze::FeatureResidual>(), running_,
                             false);
}

DrumState DrumModel::result_state() const {
    switch (outcome_->kind) {
    case DrumOutcome::Kind::Cancelled: return DrumState::Cancelled;
    case DrumOutcome::Kind::Interrupted: return DrumState::Interrupted;
    case DrumOutcome::Kind::Failed:
        // The analyzer's own sentence; only this one has a state of its own.
        return outcome_->message.find("too few clean hits") != std::string::npos ? DrumState::TooFewHits
                                                                                  : DrumState::Error;
    case DrumOutcome::Kind::Report: break;
    }
    if (cfg_.free_slots < static_cast<int>(proposal_.steps.size())) return DrumState::NotEnoughSlots;
    if (!edited_.empty()) return DrumState::Edited;
    const auto& fit = outcome_->result.report.fit;
    if (fit.tier == sonora::tonematch::Tier::NotReached) return DrumState::NotReached;
    const auto meters = meters_now();
    if (count_within(meters) == static_cast<int>(meters.size())) return DrumState::Matched;
    if (fit.stop == analyze::FitStop::Budget) return DrumState::BudgetReached;
    return DrumState::PartlyMatched;
}

DrumState DrumModel::state_now() {
    sync_inputs();
    if (applied_) return DrumState::Applied;
    if (running_) return DrumState::Searching;
    if (outcome_) return result_state();
    return input_state();
}

DrumEnabled DrumModel::enabled_for(DrumState s) const {
    DrumEnabled e;
    if (s == DrumState::Searching) {
        e.stop = true;
        return e;
    }
    if (s == DrumState::Applied) {
        e.open_insert_panel = e.close = true;
        return e;
    }
    const Enabled in = base_.view().enabled;  // reference, region and source rules are the chain flow's
    e.cancel = true;
    e.choose_file = in.choose_file;
    e.handles = in.handles;
    e.suggest = in.suggest;
    e.use_region = in.use_region;
    e.class_select = true;
    e.mix_toggle = in.isolation;
    e.isolation = in.isolation;
    e.backend = in.backend;
    e.choose_track = in.choose_di;
    e.good_enough = true;
    const bool retry = s == DrumState::Ready || s == DrumState::Cancelled || s == DrumState::Interrupted ||
                       s == DrumState::Error || s == DrumState::TooFewHits;
    e.match = retry && !report_ready() && input_state() == DrumState::Ready;
    const bool result = report_ready();
    e.apply = result && s != DrumState::NotEnoughSlots;
    return e;
}

std::string DrumModel::status_for(DrumState s, const View& base, const DrumView& v) const {
    const std::string who = class_word(cfg_.cls);
    const int n_not = static_cast<int>(v.meters.size()) - v.within_count;
    switch (s) {
    case DrumState::Empty: return base.status;
    case DrumState::RefInvalid: return base.status;
    case DrumState::RefTooShort: return base.status;
    case DrumState::RegionSilent: return base.status;
    case DrumState::NoRegion: return "Mark 5 to 30 s where the " + who + " plays.";
    case DrumState::NoSource: return "Choose the audio file of your " + who + " track.";
    case DrumState::NoModel: return "Drum stem model not installed. Choose HPSS (local) to continue.";
    case DrumState::Ready:
        if (base_.inputs().sample_rate > 0.0 && std::fabs(base_.inputs().sample_rate - kAnalysisRate) > 0.5)
            return "Analysed at 48 kHz: the file is converted for the analysis.";
        return "Ready. Match runs offline; no network.";
    case DrumState::Searching: return "Searching. The best chain so far is shown.";
    case DrumState::Matched: return "Matched: every feature within tolerance for this tier.";
    case DrumState::PartlyMatched:
        return "Partly matched: " + plural(n_not, "feature", "features") +
               " not within tolerance. Residuals show what the chain cannot reach.";
    case DrumState::BudgetReached:
        return "Stopped at budget" +
               (progress_.known ? ": " + std::to_string(progress_.evaluation) + " of " +
                                      std::to_string(progress_.budget) + " evaluations"
                                : std::string()) +
               ". Best chain found; not converged.";
    case DrumState::NotReached:
        return "Not reached: no feature is within the Approximate gate. The chain found is shown; apply it only if it sounds right.";
    case DrumState::TooFewHits: return cap(outcome_->message);
    case DrumState::Cancelled: return "Search stopped. Nothing is written to the track.";
    case DrumState::Interrupted:
        return "Search interrupted: the analyzer stopped before it wrote a report. No chain kept.";
    case DrumState::Error: return "Match failed: " + outcome_->message;
    case DrumState::Edited:
        return "Edited after the match: the residuals are from the search, not from your edit.";
    case DrumState::NotEnoughSlots:
        return not_enough_slots_text(proposal_.steps.size(), static_cast<std::size_t>(cfg_.free_slots));
    case DrumState::Applied: return "Applied as one undo step. Undo restores the track's inserts.";
    }
    return {};
}

void DrumModel::fill_progress(DrumView& v) const {
    if (running_ || (outcome_ && outcome_->kind == DrumOutcome::Kind::Cancelled)) {
        v.show_progress = progress_.known;
        v.evaluation = progress_.evaluation;
        v.budget = progress_.budget;
    } else if (report_ready() && progress_.known) {
        v.show_progress = true;
        v.evaluation = progress_.evaluation;
        v.budget = progress_.budget;
    }
    if (v.show_progress)
        v.progress_text = "Evaluations " + std::to_string(v.evaluation) + " / " + std::to_string(v.budget);
}

namespace {

HitStrip make_strip(const char* title, const analyze::HitMap& m) {
    HitStrip s;
    s.title = title;
    int n = 0;
    for (const auto& h : m.hits) {
        HitChip c;
        c.used = h.used;
        c.number = h.used ? ++n : 0;
        c.label = (h.used ? std::to_string(c.number) + "  " : std::string()) + fmt("%.2f", h.onset_s) + " s";
        c.reason = h.reason;
        c.peak = fmt("%.1f", h.peak_db) + " dB";
        s.chips.push_back(std::move(c));
    }
    s.count_text = std::to_string(m.used()) + " used of " + plural(static_cast<int>(m.hits.size()), "hit", "hits") +
                   " (min " + std::to_string(analyze::kMinCleanHits) + ")";
    return s;
}

}  // namespace

void DrumModel::fill_result(DrumView& v) const {
    const DrumResult& r = outcome_->result;
    v.show_hits = true;
    v.reference_hits = make_strip("Reference hits", r.reference_hits);
    v.owner_hits = make_strip("Your hits", r.owner_hits);
    v.show_badge = true;
    v.badge = make_badge(tier_of(r.report.fit.tier));
    for (const auto& row : r.report.fit.features) {
        if (row.name == "body.f0_hz") {
            v.body_pitch_note = row.reason;  // a residual, not a verdict
            continue;
        }
        if (!row.passed && !row.reason.empty()) v.tier_notes.push_back(row.reason);
    }
    v.mode_text = r.report.fit.mode == sonora::tonematch::Mode::Mix ? "Mixed song: at most Approximate"
                                                                      : "Isolated stem: up to Matched";
    v.cards = build_drum_cards(proposal_, edited_);
}

DrumView DrumModel::view() {
    DrumView v;
    v.state = state_now();
    const View base = base_.view();
    v.cls = class_word(cfg_.cls);
    v.title = std::string("Tone Match Drum  -  ") + cap(v.cls);
    v.force_mix = force_mix_;
    v.good_enough = good_enough_;
    const auto in = base_.inputs();
    v.source_text = in.di_path.empty() ? "Your " + v.cls + " track: none"
                                       : "Your " + v.cls + " track  " +
                                             std::filesystem::path(in.di_path).filename().string() + "  (" +
                                             fmt("%.1f", in.di_length_s) + " s)";
    v.mode_text = force_mix_ ? "Mixed song (you said so)" : "The analyzer decides: isolated stem or mixed song";
    if (base.isolation_on && !base.backend_ml) v.isolation_note = "HPSS (local) limits the level to Approximate.";
    v.chain_title = running_ ? "PROPOSED CHAIN - best so far" : "PROPOSED CHAIN";
    fill_progress(v);
    v.meters = meters_now();
    v.within_count = count_within(v.meters);
    if (report_ready()) fill_result(v);
    v.ab_note = report_ready() ? "A/B is not available in this build: the chain cannot be rendered for listening yet."
                               : std::string();
    v.enabled = enabled_for(v.state);
    v.status = status_for(v.state, base, v);
    v.held = v.state == DrumState::RefInvalid || v.state == DrumState::RefTooShort ||
             v.state == DrumState::RegionSilent || v.state == DrumState::NoModel ||
             v.state == DrumState::TooFewHits || v.state == DrumState::Interrupted || v.state == DrumState::Error ||
             v.state == DrumState::NotEnoughSlots;
    return v;
}

}  // namespace sonora::ui_tone_match
