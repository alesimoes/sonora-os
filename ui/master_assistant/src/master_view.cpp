// SPDX-License-Identifier: GPL-3.0-or-later
//
// MasterModel::view(): every string and enabled flag of the spec's section 4,
// computed here so the window only draws.
#include <cmath>

#include "sonora/ui_master_assistant/master_apply.h"
#include "sonora/ui_master_assistant/master_format.h"
#include "sonora/ui_master_assistant/master_model.h"

namespace sonora::ui_master {

using namespace sonora::analyze;

Enabled MasterModel::enabled_for(State s) const {
    Enabled e;
    if (s == State::Analysing) {
        e.stop = true;
        return e;
    }
    if (s == State::Applied) {
        e.close = true;
        e.open_master_strip = true;
        return e;
    }
    e.choose_source = e.target = e.scope = e.curve = e.cancel = true;
    e.analyse = can_analyse();
    const bool chain = chain_state(s);
    e.apply = chain;
    e.ab = chain && cfg_.ab_preview;
    e.open_mix_balance = (s == State::FixInMix || s == State::AlreadyDense) && cfg_.mix_balance_available;
    return e;
}

std::string MasterModel::first_fix_status() const {
    const std::vector<std::string> why = fix_reasons(report_.before);
    return "Fix in the mix: " + why.front() + ". A master chain cannot fix this without harm. No chain is offered.";
}

std::string MasterModel::status_for(State s) const {
    switch (s) {
    case State::NoSource:
        return "Choose the mix to analyse: a file of the master. Analysing changes nothing.";
    case State::Empty: return "Analyse the mix to see where it stands. Analysing changes nothing.";
    case State::NoAudio:
        return src_.ok ? "The mix has no audio to analyse. Bounce a mix to the master first."
                       : "This file cannot be read as audio.";
    case State::NoRegion: return "Mark a region of the file, or choose Whole song.";
    case State::NoReference: return "No reference file: the Sonora curve is used.";
    case State::RefUnreadable:
        return "This file cannot be read as audio. The Sonora curve is not used in its place.";
    case State::RefTooShort: return "The reference is shorter than 10 s.";
    case State::Analysing:
        if (!progress_.known) return "Reading the mix and measuring it. No network.";
        if (progress_.evaluation >= progress_.budget) return "Checking the whole song against the target.";
        return fmt("Searching: %d of %d evaluations. The chain is shown when the search ends.",
                   progress_.evaluation, progress_.budget);
    case State::Matched: return "Matched: every measure within tolerance.";
    case State::PartlyMatched: {
        const auto rows = measure_rows(report_);
        const int red = count_tone(rows, Tone::Beyond), amber = count_tone(rows, Tone::Close);
        if (red > 0)
            return fmt("Partly matched: %d measure%s red. Each red row says why.", red, red == 1 ? "" : "s");
        return fmt("Partly matched: %d measure%s close. Each row says where.", amber, amber == 1 ? "" : "s");
    }
    case State::BudgetReached: {
        const int budget = progress_.known ? progress_.budget : report_.evaluations;
        return fmt("Stopped at budget: %d of %d evaluations. Best chain found; not converged.", report_.evaluations,
                   budget);
    }
    case State::CrestLimit:
        return fmt("Partly matched: loudness is short by %.1f LU. The crest limit holds.",
                   loudness_shortfall_lu(report_));
    case State::FixInMix: return first_fix_status();
    case State::AlreadyDense:
        return fmt("Fix in the mix: the master is already dense (PLR %.1f dB, under 8 dB). Nothing is left to trade "
                   "for loudness.",
                   report_.before.plr_db);
    case State::Edited:
        return "Edited after the proposal: the verdicts are from the search, not from your edit.";
    case State::Cancelled: return "Search stopped. No chain kept. The master is unchanged.";
    case State::Interrupted:
        return "Analysis interrupted: the analyzer stopped before it wrote a report. No chain kept.";
    case State::Error: return "Master assistant failed: " + result_->message;
    case State::Applied: return "Applied as one undo step. Undo restores the Master chain exactly.";
    }
    return {};
}

void MasterModel::fill_target(View& v) const {
    v.source_name = have_src_ ? src_.name : std::string();
    v.destination = master_destination_name(target_.destination);
    v.lufs = target_.lufs;
    v.ceiling_dbtp = target_.ceiling_dbtp;
    v.target_text = target_text(target_);
    v.scope_region = scope_region_;
    v.region_text = scope_region_ && region_end_ > region_start_
                        ? fmt("%.1f - %.1f s", region_start_, region_end_)
                        : std::string("no region");
    v.curve_reference = curve_reference_;
    v.low_end = analyze::master_low_end_name(low_end());
    v.curve_text = curve_reference_ && have_ref_ && ref_.ok ? "Curve: reference, " + ref_.name : "Curve: Sonora";
}

void MasterModel::fill_progress(View& v) const {
    v.show_progress = running_;
    if (!running_) return;
    v.evaluation = progress_.evaluation;
    v.budget = progress_.budget;
    if (!progress_.known) {
        v.phase = 1;
        v.progress_text = "1 of 3 Reading";
    } else if (progress_.evaluation >= progress_.budget) {
        v.phase = 3;
        v.progress_text = "3 of 3 Checking";
        v.progress_fraction = 1.0;
    } else {
        v.phase = 2;
        v.progress_text = fmt("2 of 3 Searching  %d / %d", progress_.evaluation, progress_.budget);
        v.progress_fraction = progress_.budget > 0 ? double(progress_.evaluation) / progress_.budget : 0.0;
    }
}

void MasterModel::fill_result(View& v, State s) const {
    const bool fix = s == State::FixInMix || s == State::AlreadyDense;
    const bool chain = chain_state(s) || s == State::AlreadyDense;
    v.has_diagnosis = has_result();
    v.cost = cost_rows(has_result() && s != State::FixInMix ? &report_ : nullptr, target_);
    v.chain_title = "PROPOSED CHAIN";
    if (!v.has_diagnosis) return;

    v.tiles = diagnosis_tiles(report_.before, target_);
    v.stereo = stereo_rows(report_.before);
    // A fix-in-the-mix report offers no chain: its bars are the mix's own.
    v.bands = fix ? band_bars(report_.before, nullptr) : band_bars(report_.after, &report_.before);
    v.worst_band = worst_band_text(fix ? report_.before : report_.after);
    if (!fix) {
        v.measures = measure_rows(report_);
        v.dynamic_line = dynamic_line(report_);
    }
    if (chain) v.cards = chain_cards(report_.proposal, edited_, s == State::AlreadyDense);
    if (fix) {
        const std::vector<std::string> why = fix_reasons(report_.before);
        v.show_fix = true;
        v.fix_title = "FIX IN THE MIX";
        v.fix_reason = why.empty() ? report_.fix_in_mix_reason : why.front() + " on the master.";
        for (std::size_t i = 1; i < why.size(); ++i) v.fix_more.push_back(why[i]);
    }
}

void MasterModel::fill_footer(View& v, State s) const {
    const bool chain = chain_state(s) || s == State::Applied;
    v.ab_after = ab_after_;
    v.mix_balance_tip = cfg_.mix_balance_available ? std::string() : std::string("Mix Balance is not in this build.");
    if (!has_result() || !chain) return;
    const double gain = report_.matched_ab_gain_db;
    const std::string what = std::fabs(gain) < 0.05 ? std::string("Levels already equal: 0.0 dB")
                                                     : fmt("Louder side turned down %.1f dB", std::fabs(gain));
    v.matched_badge = cfg_.ab_preview;
    if (cfg_.ab_preview) {
        v.gain_text = what;
    } else {
        // Never an unmatched A/B: without a matched preview the toggle is off,
        // and this says so rather than leaving a dead control.
        v.gain_text = "A matched A/B would turn the louder side down " + fmt("%.1f dB", std::fabs(gain)) + ".";
        v.ab_note =
            "A/B is off: this build has no render path for a loudness-matched preview, and unmatched listening is "
            "not offered.";
    }
    if (s == State::Applied) v.applied_label = kApplyLabelPrefix + target_label(report_.target);
}

View MasterModel::view() const {
    View v;
    const State s = state();
    v.state = s;
    v.status = !held_text_.empty() ? held_text_ : status_for(s);
    v.held = !held_text_.empty() || s == State::Error || s == State::Interrupted || s == State::FixInMix ||
             s == State::AlreadyDense || s == State::NoAudio || s == State::RefUnreadable;
    v.enabled = enabled_for(s);
    fill_target(v);
    fill_progress(v);
    fill_result(v, s);
    fill_footer(v, s);
    return v;
}

}  // namespace sonora::ui_master
