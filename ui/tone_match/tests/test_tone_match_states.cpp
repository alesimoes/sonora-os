// SPDX-License-Identifier: GPL-3.0-or-later
//
// One test per row of the spec's state table (docs/design/tone-match.md,
// section 4): the state, the exact status line, which controls are enabled
// and whether the refusal is held. The states are checked, not the pixels.
#include <algorithm>

#include "tone_match_test_support.h"

using namespace sonora::ui_tone_match;
using namespace sonora::ui_tone_match::test;
namespace analyze = sonora::analyze;

namespace {

int test_empty() {
    ToneMatchModel m(config());
    const View v = m.view();
    CHECK(v.state == State::Empty);
    CHECK_EQ_STR(v.status, "Drop a reference audio file here, or choose a file.");
    CHECK(v.enabled.choose_file && v.enabled.class_select && v.enabled.help);
    CHECK(!v.enabled.match && !v.enabled.apply && !v.enabled.use_region && !v.enabled.handles);
    CHECK(!v.held);
    return 0;
}

int test_reference_invalid() {
    ToneMatchModel m(config());
    ReferenceInfo bad;
    bad.path = "/refs/notes.txt";
    bad.name = "notes.txt";
    bad.ok = false;
    m.load_reference(bad);
    const View v = m.view();
    CHECK(v.state == State::RefInvalid);
    CHECK_EQ_STR(v.status, "This file cannot be read as audio.");
    CHECK(v.held);
    CHECK_EQ_STR(v.reference_name, "notes.txt");  // the name is kept
    CHECK(v.enabled.choose_file && v.enabled.cancel && !v.enabled.match && !v.enabled.handles);
    return 0;
}

int test_reference_too_short() {
    ToneMatchModel m(config());
    m.load_reference(make_ref(4.9));
    const View v = m.view();
    CHECK(v.state == State::RefTooShort);
    CHECK_EQ_STR(v.status, "The file is shorter than 5 s.");
    CHECK(v.held && v.enabled.choose_file && !v.enabled.use_region);
    return 0;
}

int test_no_region_then_use() {
    ToneMatchModel m(config());
    m.load_reference(make_ref());
    View v = m.view();
    CHECK(v.state == State::NoRegion);
    CHECK_EQ_STR(v.status, "Mark 5 to 30 s where the guitar is exposed.");
    CHECK(v.region_suggested && !v.region_confirmed);
    CHECK(v.enabled.handles && v.enabled.suggest && v.enabled.use_region);
    CHECK(!v.enabled.match && !v.enabled.record_di);
    CHECK_EQ_STR(v.region_text, "Region 20.0 s  (0.0 to 20.0 s)");
    m.use_region();
    CHECK(m.state() == State::NoDi);
    return 0;
}

int test_suggest_is_loudest_20_seconds() {
    ToneMatchModel m(config());
    m.load_reference(make_ref(120.0, 48000.0, 0.001, 55.0, 75.0));
    const View v = m.view();
    CHECK(v.region_start_s > 54.0 && v.region_start_s < 56.0);
    CHECK(v.region_end_s - v.region_start_s > 19.99 && v.region_end_s - v.region_start_s < 20.01);
    return 0;
}

int test_region_silent() {
    ToneMatchModel m(config());
    m.load_reference(make_ref(60.0, 48000.0, 0.0));
    m.use_region();
    const View v = m.view();
    CHECK(v.state == State::RegionSilent);
    CHECK_EQ_STR(v.status, "The region has no signal. Mark another region.");
    CHECK(v.held && v.enabled.handles && !v.enabled.match && !v.enabled.record_di);
    return 0;
}

int test_no_di() {
    Config c = config();
    c.record_di_available = true;
    ToneMatchModel m(c);
    m.load_reference(make_ref());
    m.use_region();
    const View v = m.view();
    CHECK(v.state == State::NoDi);
    CHECK_EQ_STR(v.status, "Record a DI take of 20.0 s on this track first.");
    CHECK(v.enabled.record_di && v.enabled.choose_di && v.enabled.choose_file && v.enabled.cancel);
    CHECK(!v.enabled.match);
    return 0;
}

int test_record_di_is_off_when_it_cannot_record() {
    ToneMatchModel m(config());  // record_di_available false
    m.load_reference(make_ref());
    m.use_region();
    CHECK(!m.view().enabled.record_di);  // never an enabled button that does nothing
    return 0;
}

int test_ready_and_sample_rate_note() {
    ToneMatchModel m(config());
    make_ready(m);
    View v = m.view();
    CHECK(v.state == State::Ready);
    CHECK_EQ_STR(v.status, "Ready. Match runs offline; no network.");
    CHECK(v.enabled.match && !v.enabled.stop && !v.enabled.apply);
    CHECK_EQ_STR(v.di_text, "Tone Match DI 3.wav  (20.0 s)");

    ToneMatchModel n(config());
    make_ready(n, make_ref(60.0, 44100.0));
    v = n.view();
    CHECK(v.state == State::Ready);  // information, not an error
    CHECK_EQ_STR(v.status, "Analysed at 48 kHz: the file is converted for the analysis.");
    CHECK(v.enabled.match && !v.held);
    return 0;
}

int test_analysing() {
    ToneMatchModel m(config());
    make_ready(m);
    ToneMatchRequest req;
    CHECK(m.make_request(req));
    m.begin_run();
    RunProgress p;
    p.known = true;
    p.evaluation = 132;
    p.budget = 400;
    p.best = guitar_residuals(0.5);
    m.on_progress(p);
    const View v = m.view();
    CHECK(v.state == State::Analysing);
    CHECK_EQ_STR(v.status, "Searching. The best chain so far is shown.");
    CHECK(v.enabled.stop && !v.enabled.match && !v.enabled.apply && !v.enabled.cancel && !v.enabled.choose_file);
    CHECK(v.show_progress);
    CHECK_EQ_STR(v.progress_text, "Evaluations 132 / 400");
    CHECK_EQ_STR(v.chain_title, "PROPOSED CHAIN - best so far");
    CHECK(v.meters.size() == 5 && v.meters[0].best_so_far);
    CHECK(v.meters[0].tone == Tone::Within);
    CHECK(v.cards.empty());
    // While searching nothing else may change.
    m.set_di("/other.wav", 3.0);
    m.drag_end(10.0);
    CHECK(m.state() == State::Analysing);
    return 0;
}

int test_analysing_without_residuals_never_reads_zero() {
    ToneMatchModel m(config());
    make_ready(m);
    m.begin_run();
    const View v = m.view();
    CHECK(!v.show_progress);  // nothing was said yet
    for (const auto& mt : v.meters) {
        CHECK(mt.tone == Tone::None);
        CHECK_EQ_STR(mt.readout, "not measured");
    }
    return 0;
}

int test_matched() {
    ToneMatchModel m(config());
    make_ready(m);
    run_to(m, report_outcome(make_report(guitar_residuals(0.5), true)));
    const View v = m.view();
    CHECK(v.state == State::Matched);
    CHECK_EQ_STR(v.status, "Matched: every feature within tolerance.");
    CHECK(v.enabled.apply && v.enabled.ab && v.enabled.cancel && !v.enabled.match);
    CHECK(v.within_count == 5);
    CHECK(v.cards.size() == 5);
    return 0;
}

int test_partly_matched_counts_features() {
    auto res = guitar_residuals(0.5);
    for (auto& r : res)
        if (r.family == "harmonics" || r.family == "fizz") {
            r.distance = 3.0 * r.tolerance;
            r.verdict = analyze::verdict_for(r.distance, r.tolerance);
        }
    ToneMatchModel m(config());
    make_ready(m);
    run_to(m, report_outcome(make_report(res, true)));
    const View v = m.view();
    CHECK(v.state == State::PartlyMatched);
    CHECK_EQ_STR(v.status,
                 "Partly matched: 2 features beyond tolerance. Residuals show what the chain cannot reach.");
    CHECK(v.enabled.apply && v.enabled.ab && v.enabled.cancel);
    CHECK(v.within_count == 3);
    return 0;
}

int test_one_feature_is_singular() {
    auto res = guitar_residuals(0.5);
    for (auto& r : res)
        if (r.family == "fizz") {
            r.distance = 5.0 * r.tolerance;
            r.verdict = analyze::Verdict::Red;
        }
    ToneMatchModel m(config());
    make_ready(m);
    run_to(m, report_outcome(make_report(res, true)));
    CHECK_EQ_STR(m.view().status,
                 "Partly matched: 1 feature beyond tolerance. Residuals show what the chain cannot reach.");
    return 0;
}

int test_unmeasured_feature_is_not_a_match() {
    auto res = guitar_residuals(0.5);
    res.erase(std::remove_if(res.begin(), res.end(), [](const auto& r) { return r.family == "fizz"; }), res.end());
    ToneMatchModel m(config());
    make_ready(m);
    run_to(m, report_outcome(make_report(res, true)));
    const View v = m.view();
    CHECK(v.state == State::PartlyMatched);  // a missing measure is never a pass
    CHECK(v.meters[4].tone == Tone::None && v.meters[4].readout == "not measured");
    CHECK_EQ_STR(v.status,
                 "Partly matched: 1 feature could not be measured. Residuals show what the chain cannot reach.");
    return 0;
}

int test_budget_reached() {
    ToneMatchModel m(config());
    make_ready(m);
    run_to(m, report_outcome(make_report(guitar_residuals(1.4), true, true)));
    const View v = m.view();
    CHECK(v.state == State::BudgetReached);
    CHECK_EQ_STR(v.status, "Stopped at budget: 400 of 400 evaluations. Best chain found; not converged.");
    CHECK(v.enabled.apply && v.enabled.ab);
    return 0;
}

int test_no_captures_installed() {
    ToneMatchModel m(config());
    make_ready(m);
    run_to(m, report_outcome(make_report(guitar_residuals(0.5), false)));
    const View v = m.view();
    CHECK(v.state == State::NoCaptures);
    CHECK_EQ_STR(v.status, "no captures installed: distortion is matched by the saturator only.");
    CHECK(v.enabled.apply && v.enabled.ab && v.enabled.cancel);
    bool ghost = false;
    for (const auto& c : v.cards)
        if (c.ghost) {
            ghost = true;
            CHECK_EQ_STR(c.name, "No amp");
            CHECK_EQ_STR(c.ghost_text, "no captures installed");
        }
    CHECK(ghost);
    CHECK(v.cards.size() == 4);  // the three real steps and the ghost
    return 0;
}

int test_no_model() {
    ToneMatchModel m(config());  // ML not installed
    make_ready(m);
    m.set_backend_ml(true);
    View v = m.view();
    CHECK(v.state == State::NoModel);
    CHECK_EQ_STR(v.status, "ml stem model not installed. Choose HPSS (local) to continue.");
    CHECK(v.held && v.backend_marked);
    CHECK(v.enabled.backend && v.enabled.cancel && !v.enabled.match);
    m.set_backend_ml(false);  // the explicit pick, never a silent fallback
    CHECK(m.state() == State::Ready);
    return 0;
}

int test_ml_default_when_installed() {
    Config c = config();
    c.ml_installed = true;
    ToneMatchModel m(c);
    make_ready(m);
    ToneMatchRequest r;
    CHECK(m.make_request(r));
    CHECK(r.isolate == analyze::IsolateMode::Ml);
    m.set_backend_ml(false);
    CHECK(m.make_request(r) && r.isolate == analyze::IsolateMode::Hpss);
    m.set_isolation_on(false);
    CHECK(m.make_request(r) && r.isolate == analyze::IsolateMode::None);
    return 0;
}

int test_cancelled_keeps_nothing() {
    ToneMatchModel m(config());
    make_ready(m);
    m.begin_run();
    RunProgress p;
    p.known = true;
    p.evaluation = 40;
    p.budget = 400;
    m.on_progress(p);
    RunOutcome o;
    o.kind = RunOutcome::Kind::Cancelled;
    m.finish(o);
    const View v = m.view();
    CHECK(v.state == State::Cancelled);
    CHECK_EQ_STR(v.status, "Search stopped. No chain kept. The DI take stays on the track.");
    CHECK(v.cards.empty() && !v.enabled.apply && !v.enabled.ab);
    CHECK(v.enabled.match && v.enabled.cancel);  // Match again
    CHECK(v.show_progress && v.evaluation == 40);  // progress frozen
    CHECK(m.proposal().steps.empty());
    return 0;
}

int test_interrupted_is_held() {
    ToneMatchModel m(config());
    make_ready(m);
    RunOutcome o;
    o.kind = RunOutcome::Kind::Interrupted;
    run_to(m, o);
    const View v = m.view();
    CHECK(v.state == State::Interrupted);
    CHECK_EQ_STR(v.status, "Search interrupted: the analyzer stopped before it wrote a report. No chain kept.");
    CHECK(v.held && v.enabled.match && v.enabled.cancel && !v.enabled.apply);
    return 0;
}

int test_error_shows_the_analyzers_line() {
    ToneMatchModel m(config());
    make_ready(m);
    RunOutcome o;
    o.kind = RunOutcome::Kind::Failed;
    o.message = "ml stem model not installed";
    run_to(m, o);
    const View v = m.view();
    CHECK(v.state == State::Error);
    CHECK_EQ_STR(v.status, "Match failed: ml stem model not installed");
    CHECK(v.held && v.enabled.match && v.enabled.cancel && !v.enabled.apply);
    return 0;
}

int test_edited_after_the_match() {
    ToneMatchModel m(config());
    make_ready(m);
    run_to(m, report_outcome(make_report(guitar_residuals(0.5), true)));
    CHECK(m.edit_param(1, "drive", 24.0));
    View v = m.view();
    CHECK(v.state == State::Edited);
    CHECK_EQ_STR(v.status, "Edited after the match: the residuals are from the search, not from your edit.");
    CHECK(v.enabled.apply && v.enabled.ab && v.enabled.cancel);
    CHECK(v.cards[1].edited && !v.cards[0].edited);
    for (const auto& mt : v.meters) CHECK(mt.greyed);
    CHECK(m.proposal().steps[1].params[0].value == 24.0);
    CHECK(!m.edit_param(1, "no_such_param", 1.0));  // never a silent no-op
    CHECK(!m.edit_param(99, "drive", 1.0));
    // A value is clamped to the descriptor's range.
    CHECK(m.edit_param(1, "drive", 99.0));
    CHECK(m.proposal().steps[1].params[0].value == 36.0);
    return 0;
}

int test_not_enough_slots() {
    ToneMatchModel m(config(2));
    make_ready(m);
    run_to(m, report_outcome(make_report(guitar_residuals(0.5), true)));  // five steps
    const View v = m.view();
    CHECK(v.state == State::NotEnoughSlots);
    CHECK_EQ_STR(v.status, "Needs 5 free insert slots; this track has 2.");
    CHECK(v.held && !v.enabled.apply && v.enabled.cancel);
    m.set_free_slots(5);
    CHECK(m.state() == State::Matched);
    return 0;
}

int test_applied() {
    ToneMatchModel m(config());
    make_ready(m);
    run_to(m, report_outcome(make_report(guitar_residuals(0.5), true)));
    m.mark_applied();
    const View v = m.view();
    CHECK(v.state == State::Applied);
    CHECK_EQ_STR(v.status, "Applied as one undo step. Undo restores the track's inserts.");
    CHECK(v.enabled.open_insert_panel && v.enabled.close);
    CHECK(!v.enabled.apply && !v.enabled.match && !v.enabled.cancel);
    return 0;
}

int test_kick_and_snare_are_refused() {
    ToneMatchModel m(config());
    CHECK(!m.set_class(analyze::InstrumentClass::Kick));
    CHECK(!m.set_class(analyze::InstrumentClass::Snare));
    CHECK(m.set_class(analyze::InstrumentClass::Guitar));
    CHECK_EQ_STR(m.view().kick_snare_tooltip, "Kick and snare arrive with ADR-0311.");
    return 0;
}

int test_new_reference_clears_the_run_but_keeps_the_di() {
    ToneMatchModel m(config());
    make_ready(m);
    run_to(m, report_outcome(make_report(guitar_residuals(0.5), true)));
    m.load_reference(make_ref(90.0));
    View v = m.view();
    CHECK(v.state == State::NoRegion);
    CHECK(v.cards.empty() && !v.show_progress && !v.region_confirmed);
    CHECK_EQ_STR(v.di_text, "Tone Match DI 3.wav  (20.0 s)");
    return 0;
}

int test_changing_an_input_drops_the_result() {
    ToneMatchModel m(config());
    make_ready(m);
    run_to(m, report_outcome(make_report(guitar_residuals(0.5), true)));
    m.drag_end(24.0);  // a proposal for another region would lie
    CHECK(m.state() == State::Ready);
    CHECK(m.proposal().steps.empty());
    return 0;
}

int test_region_handles_stop_at_their_limits() {
    ToneMatchModel m(config());
    m.load_reference(make_ref(40.0));
    m.drag_start(10.0);
    m.drag_end(25.0);
    CHECK(m.view().region_start_s == 10.0 && m.view().region_end_s == 25.0);
    m.drag_end(11.0);  // 5 s minimum, it never pushes the start
    CHECK(m.view().region_start_s == 10.0 && m.view().region_end_s == 15.0);
    m.drag_end(39.0);  // 30 s maximum
    CHECK(m.view().region_end_s == 39.0);
    m.drag_end(80.0);  // the file's edge
    CHECK(m.view().region_end_s == 40.0);
    m.drag_start(-3.0);  // 30 s window from the end, never pushing it
    CHECK(m.view().region_start_s == 10.0);
    m.drag_start(39.5);  // 5 s minimum
    CHECK(m.view().region_start_s == 35.0 && m.view().region_end_s == 40.0);
    CHECK(m.view().region_confirmed);  // dragging confirms
    return 0;
}

int test_a_file_of_exactly_five_seconds() {
    ToneMatchModel m(config());
    m.load_reference(make_ref(5.0));
    CHECK(m.view().region_end_s - m.view().region_start_s > 4.99);
    m.use_region();
    CHECK(m.state() == State::NoDi);
    return 0;
}

int test_make_request_carries_the_inputs() {
    ToneMatchModel m(config());
    make_ready(m);
    m.drag_start(3.0);
    m.drag_end(24.5);
    ToneMatchRequest r;
    CHECK(m.make_request(r));
    CHECK_EQ_STR(r.reference_path, "/refs/my-reference-file.wav");  // verbatim
    CHECK_EQ_STR(r.di_path, "/takes/Tone Match DI 3.wav");
    CHECK(r.region_start_s == 3.0 && r.region_end_s == 24.5);
    CHECK(r.cls == analyze::InstrumentClass::Guitar && r.isolate == analyze::IsolateMode::Hpss);
    ToneMatchModel empty(config());
    CHECK(!empty.make_request(r));
    return 0;
}

}  // namespace

int main() {
    int rc = 0;
    rc |= test_empty();
    rc |= test_reference_invalid();
    rc |= test_reference_too_short();
    rc |= test_no_region_then_use();
    rc |= test_suggest_is_loudest_20_seconds();
    rc |= test_region_silent();
    rc |= test_no_di();
    rc |= test_record_di_is_off_when_it_cannot_record();
    rc |= test_ready_and_sample_rate_note();
    rc |= test_analysing();
    rc |= test_analysing_without_residuals_never_reads_zero();
    rc |= test_matched();
    rc |= test_partly_matched_counts_features();
    rc |= test_one_feature_is_singular();
    rc |= test_unmeasured_feature_is_not_a_match();
    rc |= test_budget_reached();
    rc |= test_no_captures_installed();
    rc |= test_no_model();
    rc |= test_ml_default_when_installed();
    rc |= test_cancelled_keeps_nothing();
    rc |= test_interrupted_is_held();
    rc |= test_error_shows_the_analyzers_line();
    rc |= test_edited_after_the_match();
    rc |= test_not_enough_slots();
    rc |= test_applied();
    rc |= test_kick_and_snare_are_refused();
    rc |= test_new_reference_clears_the_run_but_keeps_the_di();
    rc |= test_changing_an_input_drops_the_result();
    rc |= test_region_handles_stop_at_their_limits();
    rc |= test_a_file_of_exactly_five_seconds();
    rc |= test_make_request_carries_the_inputs();
    if (!rc) std::puts("ui_tone_match states: ok");
    return rc;
}
