// SPDX-License-Identifier: GPL-3.0-or-later
//
// DrumMatchModel::view(): every string, flag and number the window draws,
// from the state the model holds (spec sections 2 to 6).
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iterator>

#include "sonora/ui_tone_match/drum_apply.h"
#include "sonora/ui_tone_match/drum_model.h"
#include "sonora/ui_tone_match/drum_report_rows.h"
#include "sonora/ui_tone_match/drum_stages.h"

namespace sonora::ui_tone_match {

namespace {

constexpr double kAnalysisRate = 48000.0;

std::string fmt(const char* f, double a) {
    char b[160];
    std::snprintf(b, sizeof b, f, a);
    return b;
}

std::string plural(int n, const char* one, const char* many) { return std::to_string(n) + " " + (n == 1 ? one : many); }

std::string class_word(analyze::InstrumentClass c) { return c == analyze::InstrumentClass::Snare ? "Snare" : "Kick"; }

bool is_chip(const analyze::Hit& h) { return h.used || h.reason == "excluded by you"; }

// "Fitting Shape", "Baseline", ... and the step of the sequence it is.
struct PhaseInfo {
    const char* label;
    int index;  // 1-based in baseline, shape, timbre, [voice], verifying
};

PhaseInfo phase_info(analyze::FitPhase p, bool with_voice) {
    using analyze::FitPhase;
    switch (p) {
    case FitPhase::Baseline: return {"Baseline", 1};
    case FitPhase::WarmStart: return {"Baseline", 1};
    case FitPhase::Shape: return {"Fitting Shape", 2};
    case FitPhase::Timbre:
    case FitPhase::Fitting: return {"Fitting Timbre", 3};
    case FitPhase::Voice: return {"Fitting Voice", 4};
    case FitPhase::Verifying: return {"Verifying", with_voice ? 5 : 4};
    }
    return {"Baseline", 1};
}

}  // namespace

void DrumMatchModel::fill_reference(DrumView& v) const {
    v.reference_name = ref_.has_file() ? ref_.info().name : std::string();
    v.length_s = ref_.has_file() ? ref_.info().length_s : 0.0;
    v.region_confirmed = ref_.confirmed();
    v.region_suggested = ref_.suggested();
    v.region_start_s = ref_.start_s();
    v.region_end_s = ref_.end_s();
    v.region_text = ref_.text();
    if (source_path_.empty())
        v.source_text = "no audio in the source region";
    else
        v.source_text = "your track, " + fixed1(source_len_) + " s from " + fixed1(source_start_) + " s";
}

void DrumMatchModel::fill_mode(DrumView& v) const {
    const bool ref_ok = ref_.usable() && ref_.confirmed();
    const DrumCase c = effective_case();
    auto seg = [&](const char* id, const char* letter, const char* name, const char* tier, bool enabled, DrumCase mine) {
        ModeSegmentView s;
        s.id = id;
        s.letter = letter;
        s.name = name;
        s.tier = tier;
        s.enabled = enabled && ref_ok;
        s.selected = c == mine;
        v.modes.push_back(s);
    };
    seg("capture", "C", "Exact capture", "Exact capture", !is_mix_ && !print_path_.empty(), DrumCase::Capture);
    seg("isolated", "S", "Isolated stem", "Matched", !is_mix_, DrumCase::Isolated);
    seg("mix", "M", "Mixed song", "Approximate", true, DrumCase::Mix);
    v.is_mix = is_mix_;
    v.print_visible = c == DrumCase::Capture;
    if (v.print_visible)
        v.print_text = print_path_.empty() ? std::string("no file chosen")
                                           : std::filesystem::path(print_path_).filename().string() + "  (" +
                                                 fixed1(print_len_) + " s)";
    // What the analyzer's detector found, once it has run on `auto`.
    if (report_result() && case_ == DrumCase::Auto && !is_mix_) {
        const auto m = result_->report.fit.mode;
        if (m == tonematch::Mode::Isolated) v.detected_text = "Detected: isolated stem";
        if (m == tonematch::Mode::Mix) v.detected_text = "Detected: mixed song";
    }
}

void DrumMatchModel::fill_isolation(DrumView& v) const {
    v.stem_available = cfg_.stem_installed;
    v.stem_name = cfg_.stem_name;
    v.backend_stem = backend_stem_;
    v.backend_marked = backend_missing();
    const DrumCase c = effective_case();
    if (c == DrumCase::Isolated) {
        v.isolation_note = "Not used: the reference is an isolated stem.";
    } else if (c == DrumCase::Capture) {
        v.isolation_note = "Not used: exact capture.";
    } else if (!backend_stem_) {
        v.isolation_note = "HPSS (local) limits the level to Approximate.";
        v.isolation_note_caution = true;
    }
    const bool stem_in_use = isolation_active() && backend_stem_;
    v.nc_tag = stem_in_use && cfg_.nc && cfg_.nc("isolation", "stem");
    if (report_result() && isolation_active()) {
        const std::string name = used_stem_ ? (cfg_.stem_name.empty() ? std::string("Drum stem model") : cfg_.stem_name)
                                            : std::string("HPSS (local)");
        v.used_backend = "Used: " + name;
    }
}

void DrumMatchModel::fill_hits(DrumView& v) const {
    v.hits_available = cfg_.hits_available;
    v.hit_preview_available = cfg_.hit_preview_available;
    if (!cfg_.hits_available) {
        v.hits_note = "Hit detection is not installed in this build: the analyzer picks the hits when Match runs.";
        return;
    }
    if (!hits_current()) return;
    int chip = 0, clean = 0;
    for (const auto& h : hits_.hits) {
        HitChipView c;
        c.onset_s = h.onset_s;
        const double len = ref_.length_s();
        c.position = len > 0.0 ? std::clamp((h.onset_s - ref_.start_s()) / len, 0.0, 1.0) : 0.0;
        c.reason = h.reason;
        c.used = h.used;
        if (is_chip(h)) {
            c.chip = true;
            c.index = ++chip;
            ++clean;
            c.label = std::to_string(c.index) + "  " + fmt("%.2f", h.onset_s - ref_.start_s()) + " s";
            c.playing = hit_playing_ == c.index - 1;
        }
        v.hits.push_back(std::move(c));
    }
    v.hit_count_text = std::to_string(hits_.used()) + " used of " + std::to_string(clean) + " clean (min " +
                       std::to_string(analyze::kMinCleanHits) + ")";
}

void DrumMatchModel::fill_progress(DrumView& v) const {
    const bool shown = running_ || (result_ && result_->kind == DrumRunOutcome::Kind::Cancelled);
    if (!shown && !report_result()) return;
    v.good_enough = good_enough_;
    if (report_result()) {
        v.show_progress = false;  // a finished run shows the report, not the bar
        return;
    }
    v.show_progress = true;
    const bool with_voice = progress_.known && progress_.line.phase == analyze::FitPhase::Voice;
    const PhaseInfo pi = progress_.known ? phase_info(progress_.line.phase, with_voice) : PhaseInfo{"Baseline", 1};
    const int steps = with_voice ? 5 : 4;
    v.progress_label = std::string(pi.label) + ", step " + std::to_string(pi.index) + " of " + std::to_string(steps);
    if (progress_.known && progress_.line.total_steps > 0)
        v.progress_fraction = std::clamp(double(progress_.line.step) / double(progress_.line.total_steps), 0.0, 1.0);
}

void DrumMatchModel::fill_result(DrumView& v) const {
    const bool report = report_result();
    const analyze::TonematchDrumReport* r = report ? &result_->report : nullptr;
    DrumMeters m;
    if (report) m = build_drum_meters(r->fit.features, cls_, r->has_voice, false, !edited_.empty());
    else if (running_ && progress_.known) m = build_live_meters(progress_.line.scores, cls_);
    else m = build_live_meters({}, cls_);
    v.meters = std::move(m.groups);
    v.show_pitch = report && m.has_pitch;
    if (v.show_pitch) v.pitch = std::move(m.pitch);
    if (report) v.tier_text = drum_tier_text(*r);

    const bool timbre_kept = report && r->fit.kept == analyze::Kept::Neural && plugin_.has_timbre;
    // A separator's non-commercial licence propagates to the model fitted on
    // its output (ADR-0325 section 4).
    const bool nc =
        timbre_kept && cfg_.nc && (cfg_.nc("timbre", "model") || (used_stem_ && cfg_.nc("isolation", "stem")));
    if (report) {
        v.shape = build_shape_cards(plugin_, edited_);
        v.timbre = build_timbre_card(timbre_kept ? &plugin_ : nullptr, nc);
    } else {
        v.shape = build_shape_cards(tonematch_drum::default_state(), {});
        v.timbre = build_timbre_card(nullptr, false);
    }
    v.voice = build_voice_card();
    v.any_nc_tag = v.nc_tag || v.timbre.nc_tag;
}

DrumEnabled DrumMatchModel::enabled_for(DrumState s) const {
    DrumEnabled e;
    if (s == DrumState::Running) {
        e.stop = true;
        return e;
    }
    if (s == DrumState::Applied) {
        e.open_insert_panel = e.close = true;
        return e;
    }
    const bool result = s == DrumState::Matched || s == DrumState::PartlyMatched || s == DrumState::StoppedAtBudget ||
                        s == DrumState::NotReached || s == DrumState::Edited || s == DrumState::NoFreeSlot;
    const bool ref_ok = ref_.usable();
    e.cancel = e.choose_file = e.class_select = e.source = true;
    if (ref_ok) {
        e.handles = e.suggest = true;
        e.use_region = !ref_.confirmed();
    }
    if (ref_ok && ref_.confirmed() && s != DrumState::RegionSilent) {
        e.mode = true;
        e.print = true;
        e.isolation = isolation_active();
        e.backend_hpss = e.isolation;
        e.backend_stem = e.isolation && cfg_.stem_installed;
        e.hits = cfg_.hits_available && hits_current();
        e.good_enough = true;
    }
    if (s == DrumState::TooFewHits || s == DrumState::ClassMismatch || s == DrumState::RefInvalid ||
        s == DrumState::RefTooShort)
        e.mode = e.print = e.isolation = e.backend_hpss = e.backend_stem = false;
    if (s == DrumState::StemMissing) e.backend_hpss = true;
    e.match = (s == DrumState::Ready || s == DrumState::Cancelled || s == DrumState::Interrupted ||
               s == DrumState::Error || s == DrumState::PrintMismatch)
                  ? can_match()
                  : false;
    e.ab = result && cfg_.preview_available;
    e.apply = result && s != DrumState::NoFreeSlot;
    e.apply_native = result && native_ && cfg_.free_slots >= static_cast<int>(native_->steps.size()) && s != DrumState::NoFreeSlot;
    return e;
}

std::string DrumMatchModel::status_for(DrumState s, const DrumView& v) const {
    const std::string cname = class_word(cls_);
    switch (s) {
    case DrumState::Empty: return "Drop a reference audio file here, or choose a file.";
    case DrumState::RefInvalid: return "This file cannot be read as audio.";
    case DrumState::RefTooShort: return "The file is shorter than 5 s.";
    case DrumState::NoRegion: return "Mark 5 to 30 s where the drum plays. The suggestion avoids dense parts.";
    case DrumState::RegionSilent: return "The region has no signal. Mark another region.";
    case DrumState::NoSource:
        return "This track has no audio in the source region. Move the playhead or select another region.";
    case DrumState::NeedsClass: return "Choose Kick or Snare for this track.";
    case DrumState::StemMissing: return "Drum stem model not installed. Choose HPSS (local) to continue.";
    case DrumState::PrintMissing:
        return "Exact capture needs the processed print of the same hits. Choose the print file.";
    case DrumState::Ready:
        if (hits_changed_since_run_) return "Hit set changed: Match again to use it.";
        if (ref_.has_file() && ref_.info().ok && std::fabs(ref_.info().sample_rate - kAnalysisRate) > 0.5)
            return "Analysed at 48 kHz: the file is converted for the analysis.";
        return "Ready. Match runs offline; no network.";
    case DrumState::Running: return v.progress_label + ". The best so far is shown.";
    case DrumState::Matched: return "Matched: every feature within tolerance for this tier.";
    case DrumState::PartlyMatched: {
        const int n = count_drum_not_within(v.meters);
        if (n > 0)
            return "Partly matched: " + plural(n, "feature", "features") +
                   " beyond tolerance. Residuals show what the stages cannot reach.";
        return "Partly matched: some features could not be measured. Residuals show what the stages cannot reach.";
    }
    case DrumState::StoppedAtBudget: {
        const bool with_voice = progress_.known && progress_.line.phase == analyze::FitPhase::Voice;
        const int total = with_voice ? 5 : 4;
        const int done = progress_.known ? phase_info(progress_.line.phase, with_voice).index - 1 : total - 1;
        return "Stopped at budget: " + std::to_string(std::max(0, done)) + " of " + std::to_string(total) +
               " steps finished. Best so far kept, not converged.";
    }
    case DrumState::NotReached:
        return "Not reached: the network did not beat the native chain. The better of the two is shown.";
    case DrumState::TooFewHits: {
        int got = hits_current() ? hits_.used() : 0;
        if (!hits_current() && result_ && result_->kind == DrumRunOutcome::Kind::Failed) {
            const std::string& m = result_->message;
            const std::size_t at = m.find(" of ");
            if (at != std::string::npos && at > 0 && std::isdigit(static_cast<unsigned char>(m[at - 1]))) {
                std::size_t b = at;
                while (b > 0 && std::isdigit(static_cast<unsigned char>(m[b - 1]))) --b;
                got = std::atoi(m.substr(b, at - b).c_str());
            }
        }
        return "Too few clean hits: " + std::to_string(got) + " of " + std::to_string(analyze::kMinCleanHits) +
               " needed. Pick another region.";
    }
    case DrumState::ClassMismatch:
        return "The reference does not look like a " + cname + ": no " +
               (cls_ == analyze::InstrumentClass::Snare ? "snare band" : "low body") +
               " found. Check the class or mark another region.";
    case DrumState::PrintMismatch:
        return "The print does not match the reference hits. Choose the processed print of the same hits.";
    case DrumState::Cancelled: return "Search stopped. Nothing is written to the track.";
    case DrumState::Interrupted:
        return "Search interrupted: the analyzer stopped before it wrote a report. No chain kept.";
    case DrumState::Error: return "Match failed: " + result_->message;
    case DrumState::Edited:
        return "Edited after the match: the residuals are from the search, not from your edit.";
    case DrumState::NoFreeSlot: return no_free_slot_text();
    case DrumState::Applied: return "Applied as one undo step. Undo restores the track's inserts.";
    }
    return {};
}

DrumView DrumMatchModel::view() const {
    DrumView v;
    v.state = state();
    v.cls = analyze::instrument_class_name(cls_);
    v.title = "Tone Match Drum  -  " + class_word(cls_);
    v.class_caution = v.state == DrumState::ClassMismatch;
    if (!class_confirmed_) v.class_hint = "The track's name does not say Kick or Snare: choose one.";
    fill_reference(v);
    fill_mode(v);
    fill_isolation(v);
    fill_hits(v);
    fill_progress(v);
    fill_result(v);
    v.source_error = v.state == DrumState::NoSource;
    v.print_error = v.state == DrumState::PrintMismatch || v.state == DrumState::PrintMissing;

    v.ab_choice = ab_;
    v.in_context = in_context_;
    if (report_result()) {
        if (preview_ok_) {
            const double d = std::fabs(preview_gain_db_) < 0.05 ? 0.0 : preview_gain_db_;
            v.gain_text = "Matched to reference: " + fmt("%+.1f dB", d);
        }
        if (!cfg_.preview_available)
            v.ab_note = "A/B is not available in this build: the processed hits cannot be rendered for listening yet.";
        if (!native_) v.apply_note = "The analyzer wrote no native chain: Apply native chain is not available.";
        else if (cfg_.free_slots < static_cast<int>(native_->steps.size()))
            v.apply_note = not_enough_slots_text(native_->steps.size(), static_cast<std::size_t>(cfg_.free_slots));
    }
    v.enabled = enabled_for(v.state);
    v.status = status_for(v.state, v);
    switch (v.state) {
    case DrumState::RefInvalid:
    case DrumState::RefTooShort:
    case DrumState::RegionSilent:
    case DrumState::NoSource:
    case DrumState::StemMissing:
    case DrumState::PrintMissing:
    case DrumState::TooFewHits:
    case DrumState::ClassMismatch:
    case DrumState::PrintMismatch:
    case DrumState::Interrupted:
    case DrumState::Error:
    case DrumState::NoFreeSlot: v.held = true; break;
    default: break;
    }
    return v;
}

const char* drum_state_name(DrumState s) noexcept {
    switch (s) {
    case DrumState::Empty: return "empty";
    case DrumState::RefInvalid: return "reference_invalid";
    case DrumState::RefTooShort: return "reference_too_short";
    case DrumState::NoRegion: return "no_region";
    case DrumState::RegionSilent: return "region_silent";
    case DrumState::NoSource: return "no_source";
    case DrumState::NeedsClass: return "needs_class";
    case DrumState::StemMissing: return "stem_missing";
    case DrumState::PrintMissing: return "print_missing";
    case DrumState::Ready: return "ready";
    case DrumState::Running: return "running";
    case DrumState::Matched: return "matched";
    case DrumState::PartlyMatched: return "partly_matched";
    case DrumState::StoppedAtBudget: return "stopped_at_budget";
    case DrumState::NotReached: return "not_reached";
    case DrumState::TooFewHits: return "too_few_hits";
    case DrumState::ClassMismatch: return "class_mismatch";
    case DrumState::PrintMismatch: return "print_mismatch";
    case DrumState::Cancelled: return "cancelled";
    case DrumState::Interrupted: return "interrupted";
    case DrumState::Error: return "error";
    case DrumState::Edited: return "edited";
    case DrumState::NoFreeSlot: return "no_free_slot";
    case DrumState::Applied: return "applied";
    }
    return "empty";
}

}  // namespace sonora::ui_tone_match
