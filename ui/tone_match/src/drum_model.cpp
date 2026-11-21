// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_tone_match/drum_model.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <utility>

#include "sonora/ui_tone_match/drum_report_rows.h"
#include "sonora/ui_tone_match/drum_stages.h"

namespace sonora::ui_tone_match {

namespace {

constexpr const char* kExcludedByYou = "excluded by you";

bool is_chip(const analyze::Hit& h) { return h.used || h.reason == kExcludedByYou; }

}  // namespace

analyze::InstrumentClass class_from_track_name(const std::string& name, bool& known) {
    std::vector<std::string> words;
    std::string cur;
    for (char ch : name) {
        if (std::isalnum(static_cast<unsigned char>(ch))) cur += static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        else if (!cur.empty()) words.push_back(std::exchange(cur, {}));
    }
    if (!cur.empty()) words.push_back(cur);
    known = true;
    for (const auto& w : words) {
        if (w == "snare" || w == "snr" || w == "sn" || w == "snaredrum") return analyze::InstrumentClass::Snare;
        if (w == "kick" || w == "kik" || w == "bd" || w == "bassdrum") return analyze::InstrumentClass::Kick;
    }
    known = false;
    return analyze::InstrumentClass::Kick;
}

DrumMatchModel::DrumMatchModel(DrumConfig config) : cfg_(std::move(config)) {
    bool known = false;
    cls_ = class_from_track_name(cfg_.track_name, known);
    class_confirmed_ = known;
    plugin_ = tonematch_drum::default_state();
    // The stem model replaces HPSS when it is installed (ADR-0066).
    backend_stem_ = cfg_.stem_installed;
}

void DrumMatchModel::set_free_slots(int n) { cfg_.free_slots = n < 0 ? 0 : n; }

void DrumMatchModel::drop_result() {
    result_.reset();
    native_.reset();
    plugin_ = tonematch_drum::default_state(cls_ == analyze::InstrumentClass::Snare ? tonematch_drum::DrumClass::Snare
                                                                                     : tonematch_drum::DrumClass::Kick);
    edited_.clear();
    applied_ = false;
    ab_ = "reference";
    in_context_ = false;
    progress_ = {};
    preview_ok_ = false;
}

void DrumMatchModel::drop_hits() {
    hits_ = {};
    have_hits_ = false;
    hits_edited_ = false;
    hits_changed_since_run_ = false;
    hit_playing_ = -1;
}

void DrumMatchModel::load_reference(ReferenceInfo info) {
    if (running_) return;
    drop_result();
    drop_hits();
    ref_.load(std::move(info));
}

void DrumMatchModel::suggest_region() {
    if (running_ || !ref_.suggest()) return;
    drop_result();
}

void DrumMatchModel::use_region() {
    if (running_) return;
    ref_.confirm();
}

void DrumMatchModel::drag_start(double s) {
    if (running_ || !ref_.drag_start(s)) return;
    drop_result();
}

void DrumMatchModel::drag_end(double e) {
    if (running_ || !ref_.drag_end(e)) return;
    drop_result();
}

void DrumMatchModel::set_source(const std::string& path, double start_s, double length_s) {
    if (running_) return;
    drop_result();
    source_path_ = path;
    source_start_ = start_s;
    source_len_ = length_s;
}

void DrumMatchModel::clear_source() { set_source({}, 0.0, 0.0); }

void DrumMatchModel::set_class(analyze::InstrumentClass c) {
    if (running_ || c == analyze::InstrumentClass::Guitar) return;
    drop_result();
    cls_ = c;
    class_confirmed_ = true;
}

void DrumMatchModel::set_case(DrumCase c) {
    if (running_ || is_mix_) return;
    if (c == DrumCase::Capture && print_path_.empty()) return;
    drop_result();
    case_ = c;
}

void DrumMatchModel::set_is_mix(bool mix) {
    if (running_) return;
    drop_result();
    is_mix_ = mix;
    if (mix) case_ = DrumCase::Mix;
    else if (case_ == DrumCase::Mix) case_ = DrumCase::Auto;
}

void DrumMatchModel::set_print(const std::string& path, double length_s) {
    if (running_) return;
    drop_result();
    print_path_ = path;
    print_len_ = length_s;
}

void DrumMatchModel::clear_print() {
    set_print({}, 0.0);
    if (case_ == DrumCase::Capture) case_ = DrumCase::Auto;
}

void DrumMatchModel::set_backend_stem(bool stem) {
    if (running_) return;
    drop_result();
    backend_stem_ = stem;
}

void DrumMatchModel::set_good_enough(bool on) {
    if (!running_) good_enough_ = on;
}

bool DrumMatchModel::isolation_active() const {
    const DrumCase c = effective_case();
    return c == DrumCase::Auto || c == DrumCase::Mix;
}

bool DrumMatchModel::backend_missing() const { return isolation_active() && backend_stem_ && !cfg_.stem_installed; }

bool DrumMatchModel::hits_current() const {
    return have_hits_ && hits_key_cls_ == cls_ && hits_key_start_ == ref_.start_s() && hits_key_end_ == ref_.end_s();
}

bool DrumMatchModel::needs_hits() const {
    return cfg_.hits_available && ref_.usable() && ref_.confirmed() && !ref_.silent() && !hits_current();
}

void DrumMatchModel::set_hits(analyze::HitMap map) {
    if (running_) return;
    hits_ = std::move(map);
    have_hits_ = true;
    hits_edited_ = false;
    hits_changed_since_run_ = false;
    hit_playing_ = -1;
    hits_key_cls_ = cls_;
    hits_key_start_ = ref_.start_s();
    hits_key_end_ = ref_.end_s();
}

void DrumMatchModel::toggle_hit(std::size_t chip_index) {
    if (running_ || applied_ || !hits_current()) return;
    std::size_t n = 0;
    for (auto& h : hits_.hits) {
        if (!is_chip(h)) continue;
        if (n++ != chip_index) continue;
        h.used = !h.used;
        h.reason = h.used ? std::string() : std::string(kExcludedByYou);
        hits_edited_ = true;
        hits_changed_since_run_ = hits_changed_since_run_ || result_.has_value();
        drop_result();
        return;
    }
}

void DrumMatchModel::set_hit_playing(int chip_index) { hit_playing_ = chip_index; }

bool DrumMatchModel::report_result() const {
    return result_ && result_->kind == DrumRunOutcome::Kind::Report;
}

bool DrumMatchModel::has_result() const { return report_result(); }

DrumState DrumMatchModel::input_state() const {
    if (!ref_.has_file()) return DrumState::Empty;
    if (!ref_.file_ok()) return DrumState::RefInvalid;
    if (!ref_.usable()) return DrumState::RefTooShort;
    if (!ref_.confirmed()) return DrumState::NoRegion;
    if (ref_.silent()) return DrumState::RegionSilent;
    if (source_path_.empty()) return DrumState::NoSource;
    if (!class_confirmed_) return DrumState::NeedsClass;
    if (effective_case() == DrumCase::Capture && print_path_.empty()) return DrumState::PrintMissing;
    if (backend_missing()) return DrumState::StemMissing;
    if (hits_current() && hits_.used() < analyze::kMinCleanHits) return DrumState::TooFewHits;
    return DrumState::Ready;
}

namespace {

bool has(const std::string& text, const char* needle) {
    std::string a = text, b = needle;
    for (auto& c : a) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return a.find(b) != std::string::npos;
}

}  // namespace

DrumState DrumMatchModel::result_state() const {
    switch (result_->kind) {
    case DrumRunOutcome::Kind::Cancelled: return DrumState::Cancelled;
    case DrumRunOutcome::Kind::Interrupted: return DrumState::Interrupted;
    case DrumRunOutcome::Kind::Failed: {
        const std::string& m = result_->message;
        if (has(m, "too few clean hits")) return DrumState::TooFewHits;
        if (has(m, "does not look like") || has(m, "class mismatch")) return DrumState::ClassMismatch;
        if (has(m, "print does not match")) return DrumState::PrintMismatch;
        return DrumState::Error;
    }
    case DrumRunOutcome::Kind::Report: break;
    }
    const analyze::TonematchDrumReport& r = result_->report;
    if (cfg_.free_slots < 1) return DrumState::NoFreeSlot;
    if (!edited_.empty()) return DrumState::Edited;
    if (r.fit.tier == tonematch::Tier::NotReached) return DrumState::NotReached;
    if (r.fit.stop == analyze::FitStop::Budget) return DrumState::StoppedAtBudget;
    const DrumMeters m = build_drum_meters(r.fit.features, cls_, r.has_voice, false, false);
    const int measured = static_cast<int>(std::count_if(m.groups.begin(), m.groups.end(),
                                                        [](const DrumMeterView& g) { return g.tone != Tone::None; }));
    return measured > 0 && count_drum_not_within(m.groups) == 0 ? DrumState::Matched : DrumState::PartlyMatched;
}

DrumState DrumMatchModel::state() const {
    if (applied_) return DrumState::Applied;
    if (running_) return DrumState::Running;
    if (result_) return result_state();
    return input_state();
}

bool DrumMatchModel::can_match() const {
    // The inputs decide: a cancelled or failed run may be tried again; a
    // result is replaced only by changing an input.
    return !running_ && !applied_ && !report_result() && input_state() == DrumState::Ready;
}

bool DrumMatchModel::make_request(DrumRequest& out) const {
    if (!can_match()) return false;
    out = {};
    out.reference_path = ref_.info().path;
    out.track_path = source_path_;
    out.print_path = effective_case() == DrumCase::Capture ? print_path_ : std::string();
    out.cls = cls_;
    out.mode = effective_case();
    out.isolate = !isolation_active() ? analyze::IsolateMode::None
                                      : (backend_stem_ ? analyze::IsolateMode::Ml : analyze::IsolateMode::Hpss);
    out.region_start_s = ref_.start_s();
    out.region_end_s = ref_.end_s();
    out.source_start_s = source_start_;
    out.source_end_s = source_start_ + source_len_;
    out.good_enough = good_enough_;
    out.session_dir = cfg_.session_dir;
    return true;
}

void DrumMatchModel::begin_run() {
    if (!can_match()) return;
    drop_result();
    used_stem_ = isolation_active() && backend_stem_;
    hits_changed_since_run_ = false;
    running_ = true;
}

void DrumMatchModel::on_progress(const DrumRunProgress& p) {
    if (running_) progress_ = p;
}

void DrumMatchModel::finish(const DrumRunOutcome& outcome) {
    if (!running_) return;
    running_ = false;
    result_ = outcome;
    edited_.clear();
    if (outcome.kind == DrumRunOutcome::Kind::Report && outcome.state) {
        plugin_ = *outcome.state;
        native_ = outcome.native_chain;
    }
}

bool DrumMatchModel::edit_param(const std::string& id, double value) {
    if (!report_result() || running_ || applied_) return false;
    for (std::size_t card = 0; card < kShapeCardCount; ++card)
        for (const std::string& pid : shape_card_param_ids(card)) {
            if (pid != id) continue;
            for (std::size_t i = 0; i < tonematch_drum::kParamCount; ++i) {
                const auto p = static_cast<tonematch_drum::Param>(i);
                const tonematch_drum::ParamSpec& sp = tonematch_drum::spec(p);
                if (id != sp.id) continue;
                const float v = static_cast<float>(std::clamp(value, double(sp.min), double(sp.max)));
                if (plugin_.params[i] == v) return true;
                plugin_.params[i] = v;
                if (std::find(edited_.begin(), edited_.end(), id) == edited_.end()) edited_.push_back(id);
                return true;
            }
        }
    return false;
}

void DrumMatchModel::mark_applied() {
    if (report_result() && !running_) applied_ = true;
}

void DrumMatchModel::set_ab(const std::string& choice) {
    if (!report_result() || !cfg_.preview_available) return;
    if (choice == "reference" || choice == "mine" || (choice == "native" && native_)) ab_ = choice;
}

void DrumMatchModel::set_in_context(bool on) {
    if (report_result() && cfg_.preview_available) in_context_ = on;
}

void DrumMatchModel::set_preview_gain(bool ok, double gain_db) {
    preview_ok_ = ok;
    preview_gain_db_ = gain_db;
}

std::vector<CellSection> DrumMatchModel::shape_cells(std::size_t card) const {
    return report_result() ? build_shape_cells(plugin_, card) : std::vector<CellSection>();
}

}  // namespace sonora::ui_tone_match
