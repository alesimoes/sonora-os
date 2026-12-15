// SPDX-License-Identifier: GPL-3.0-or-later
//
// RebuildModel::view(): the states of section 4 and what each one shows.
#include <algorithm>
#include <cmath>

#include "sonora/ui_guitar_rebuild/rebuild_model.h"
#include "sonora/ui_guitar_rebuild/rebuild_rows.h"
#include "sonora/ui_guitar_rebuild/rebuild_verdict.h"

namespace sonora::ui_guitar_rebuild {

namespace {

bool is_result(State s) {
    return s == State::ResultMatched || s == State::ResultPartly || s == State::ResultNoChange;
}

}  // namespace

State RebuildModel::state() const {
    if (running_) return State::Analysing;
    if (have_ref_ && !ref_.ok) return State::ReferenceInvalid;
    if (have_ref_ && ref_.ok && ref_.length_s < kRegionMinS) return State::ReferenceTooShort;
    if (!have_ref_) return State::IdleNoReference;
    if (end_ == End::ReferenceUnreadable) return State::ReferenceInvalid;
    if (region_silent() || end_ == End::RegionSilent) return State::RegionSilent;
    if (!confirmed_) return State::IdleNoRegion;
    if (bus_ < 0) return State::IdleNoBus;
    if (have_result_) {
        if (stale_) return State::Stale;
        if (applied_) return undo_gone_ ? State::UndoRefused : State::Applied;
        if (recording_) return State::RefusedRecording;
        if (!apply_failure_.empty()) return State::ApplyRefused;
        if (nothing_to_apply()) return State::ResultNoChange;
        std::string why;
        return within_tolerance(why) ? State::ResultMatched : State::ResultPartly;
    }
    switch (end_) {
    case End::Failed: return State::Error;
    case End::Interrupted: return State::Interrupted;
    case End::Invalid: return State::InvalidProposal;
    default: break;
    }
    return analyser_ ? State::IdleReady : State::NoAnalyzer;
}

int RebuildModel::beyond_count() const {
    int n = 0;
    for (std::size_t i = 0; i < api::kRebuildRegionCount; ++i)
        n += region_verdict(i == static_cast<std::size_t>(api::RebuildRegion::Fizz), proposal_.predicted.measure.band_db[i],
                            proposal_.target.band_db[i], proposal_.tolerance_db) == Verdict::Beyond;
    n += index_verdict(proposal_.predicted.measure.mud_index_db - proposal_.target.mud_index_db) == Verdict::Beyond;
    n += index_verdict(proposal_.predicted.measure.harsh_index_db) == Verdict::Beyond;
    return n;
}

std::string RebuildModel::status(State s) const {
    const Lang l = config_.lang;
    using K = Key;
    auto t = [l](K k) { return std::string(text(l, k)); };
    switch (s) {
    case State::IdleNoReference: return t(K::StIdleNoReference);
    case State::IdleNoRegion: return t(K::StIdleNoRegion);
    case State::IdleNoBus: return t(K::StIdleNoBus);
    case State::IdleReady: return t(K::StIdleReady);
    case State::NoAnalyzer: return t(K::StNoAnalyzer);
    case State::Analysing: {
        if (progress_.iteration > 0)
            return subst(subst(t(K::StIteration), "n", std::to_string(progress_.iteration)), "db",
                        progress_.has_residual ? number(progress_.residual_db, 1, l, false) : std::string("-"));
        const Key steps[] = {K::Step1, K::Step2, K::Step3, K::Step4};
        const int n = std::clamp(step_, 1, 4);
        return subst(subst(t(K::StAnalysing), "n", std::to_string(n)), "step", t(steps[n - 1]));
    }
    case State::ResultMatched: return t(K::StMatched);
    case State::ResultPartly: {
        std::string why;
        within_tolerance(why);
        return subst(subst(t(K::StPartly), "why", why), "n", std::to_string(beyond_count()));
    }
    case State::ResultNoChange: return t(K::StNoChange);
    case State::RefusedRecording: return t(K::StRecording);
    case State::Stale: return t(K::StStale);
    case State::Applied: return t(K::StApplied);
    case State::UndoRefused: return t(K::StUndoGone);
    case State::ReferenceInvalid: return t(K::StRefInvalid);
    case State::ReferenceTooShort: return t(K::StRefShort);
    case State::RegionSilent: return t(K::StRegionSilent);
    case State::Error: return subst(t(K::StFailed), "message", message_);
    case State::Interrupted: return t(K::StInterrupted);
    case State::InvalidProposal: return subst(t(K::StInvalid), "message", message_);
    case State::ApplyRefused: return subst(t(K::StRefused), "message", apply_failure_);
    }
    return {};
}

void RebuildModel::fill_result(View& v) const {
    const ResultInput in{proposal_, config_.lang};
    v.meters = meter_rows(in);
    v.mud = mud_row(in);
    v.harsh = harsh_row(in);
    v.eq_title = subst(text(config_.lang, proposal_.render.rendered() ? Key::EqPreview : Key::EqTitle), "n", std::to_string(proposal_.corrective_eq.size()));
    v.eq_rows = eq_rows(in);
    v.eq_empty = text(config_.lang, Key::EqEmpty);
    v.layers_title = text(config_.lang, Key::LayersTitle);
    v.layers = layer_cards(in);
    v.layers_empty = text(config_.lang, Key::LayersEmpty);
    summary_line(in, v.summary, v.loudness_over, v.correlation_under);
    std::string why;
    v.within_tolerance = within_tolerance(why);
    const Lang l = config_.lang;
    v.tolerance_verdict = v.within_tolerance ? std::string(text(l, Key::WithinTolerance))
                                             : subst(text(l, Key::OutsideTolerance), "why", why);
    const api::RebuildPrediction& r = proposal_.predicted;
    const Key stop = r.stop == api::RebuildStop::WithinTolerance ? Key::StopWithin
                     : r.stop == api::RebuildStop::PrecisionExhausted ? Key::StopPrecision : Key::StopCap;
    v.iterations_text = subst(subst(text(l, Key::Iterations), "n", std::to_string(r.iterations)), "why", text(l, stop));
    v.will_render_track = proposal_.render.rendered();
    if (v.will_render_track) v.apply_note = text(l, Key::ApplyNote);
    v.notes = proposal_.notes;
    v.curve_rows = curve_rows(in);
    v.curve = curve_points(in);
}

View RebuildModel::view() const {
    const Lang l = config_.lang;
    View v;
    v.state = state();
    v.status = status(v.state);
    v.help = text(l, Key::Help);
    v.buses = config_.buses;
    v.bus_index = bus_;
    v.bus_text = bus_ >= 0 ? config_.buses[static_cast<std::size_t>(bus_)].name : text(l, Key::BusEmpty);
    v.reference_name = have_ref_ ? ref_.name : std::string();
    v.length_s = have_ref_ ? ref_.length_s : 0.0;
    v.have_region = ref_usable();
    v.region_confirmed = confirmed_;
    v.region_start_s = start_;
    v.region_end_s = end_s_;
    if (v.have_region)
        v.region_readout = subst(subst(subst(text(l, Key::RegionReadout), "length", number(end_s_ - start_, 1, l, false)),
                                     "start", number(start_, 1, l, false)),
                                "end", number(end_s_, 1, l, false));
    v.tolerance_db = tolerance_db_;
    v.tolerance_text = number(tolerance_db_, 2, l, false) + " dB";
    v.can_set_tolerance = !running_;
    v.analyse_label = text(l, have_result_ ? Key::AnalyseAgain : Key::Analyse);

    const bool busy = running_;
    v.can_cancel_run = busy;
    v.can_close = !busy;
    v.can_choose_file = !busy;
    v.can_choose_bus = !busy;
    v.can_region = !busy && v.have_region;
    v.can_suggest = v.can_use_region = v.can_region;
    v.can_analyse = can_analyse();
    v.can_apply = can_apply();
    v.can_undo = v.state == State::Applied;
    v.applied = applied_;
    v.step = busy ? step_ : 0;
    v.iteration = busy ? progress_.iteration : 0;
    v.has_residual = busy && progress_.has_residual;
    if (v.has_residual) v.residual = number(progress_.residual_db, 1, l, false) + " dB";
    v.stop_label = text(l, Key::Stop);
    // A file that cannot be read keeps its name, but nothing else is enabled.
    if (v.state == State::ReferenceInvalid || v.state == State::ReferenceTooShort) v.can_choose_bus = false;

    v.has_result = have_result_;
    v.greyed = have_result_ && stale_;
    if (have_result_) {
        fill_result(v);
        if (is_result(v.state)) v.approximate = text(l, Key::Approximate);
    }
    return v;
}

}  // namespace sonora::ui_guitar_rebuild
