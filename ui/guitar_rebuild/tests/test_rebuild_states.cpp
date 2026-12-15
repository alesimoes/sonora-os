// SPDX-License-Identifier: GPL-3.0-or-later
//
// Every state of docs/design/guitar-rebuild.md section 4, by its status line
// and enabled flags, driven through the fake analyser.
#include "rebuild_test_support.h"

using namespace sonora::ui_guitar_rebuild;
using namespace sonora::ui_guitar_rebuild::test;
namespace api = sonora::api;

namespace {

int idle_states() {
    RebuildModel m(config(-1));
    View v = m.view();
    CHECK(v.state == State::IdleNoReference);
    CHECK_EQ_STR(v.status, "Drop a reference audio file here, or choose a file.");
    CHECK(v.can_choose_file && v.can_choose_bus && !v.can_analyse && !v.can_apply);

    m.load_reference(reference());
    v = m.view();
    CHECK(v.state == State::IdleNoRegion);
    CHECK_EQ_STR(v.status, "Mark 5 to 30 s where the guitar is exposed.");
    CHECK_EQ_STR(v.region_readout.substr(0, 11), "Region 15.0");
    CHECK(v.can_suggest && v.can_use_region && !v.can_analyse);

    m.use_region();
    CHECK(m.view().state == State::IdleNoBus);
    CHECK_EQ_STR(m.view().status, "Choose the guitar bus to analyse.");
    CHECK_EQ_STR(m.view().bus_text, "Choose a bus");

    m.set_bus(0);
    v = m.view();
    CHECK(v.state == State::IdleReady && v.can_analyse);
    CHECK_EQ_STR(v.status, "Ready. Analysis runs offline; no network.");
    return 0;
}

int preselected_bus_and_reset() {
    RebuildModel m(config(1));
    CHECK(m.view().bus_index == 1 && m.view().bus_text == "Drums");
    // A new window starts from nothing: a fresh model has no reference of an earlier one.
    CHECK(m.view().reference_name.empty());
    return 0;
}

int reference_problems() {
    RebuildModel m(config());
    m.load_reference(reference(40.0, false));
    CHECK(m.view().state == State::ReferenceInvalid);
    CHECK_EQ_STR(m.view().status, "This file cannot be read as audio.");
    CHECK(m.view().can_choose_file && !m.view().can_analyse);
    CHECK_EQ_STR(m.view().reference_name, "my-reference.wav");   // the name is kept

    m.load_reference(reference(4.0));
    CHECK(m.view().state == State::ReferenceTooShort);
    CHECK_EQ_STR(m.view().status, "The file is shorter than 5 s.");

    sonora::ui_tone_match::ReferenceInfo quiet = reference(40.0, true, 0.0);
    m.load_reference(quiet);
    m.use_region();
    CHECK(m.view().state == State::RegionSilent);
    CHECK_EQ_STR(m.view().status, "The region has no signal. Mark another region.");
    CHECK(m.view().can_region && !m.view().can_analyse);
    return 0;
}

int region_limits() {
    RebuildModel m(config());
    m.load_reference(reference(40.0));
    m.drag_start(0.0);
    m.drag_end(38.0);   // at most 30 s from the start
    View v = m.view();
    CHECK(v.region_end_s - v.region_start_s == 30.0 && v.region_confirmed);
    m.drag_end(1.0);    // at least 5 s
    v = m.view();
    CHECK(v.region_end_s - v.region_start_s == 5.0);
    m.drag_start(39.0);  // never pushes the other handle
    v = m.view();
    CHECK(v.region_end_s == 5.0 && v.region_start_s == 0.0);
    return 0;
}

int analysing_and_cancel() {
    RebuildModel m = ready_model();
    FakeRebuildRunner r;
    r.steps = {{2}};
    RebuildRequest req;
    CHECK(m.make_request(req));
    CHECK(req.bus_id == "21" && req.reference_path == "/refs/my-reference.wav" && req.region_end_s > req.region_start_s);
    std::string err;
    CHECK(r.start(req, err));
    m.begin_run();
    CHECK_EQ_STR(m.view().status, "Analysing: step 1 of 4, reading the reference.");
    RunProgress p;
    RunOutcome o;
    CHECK(!r.poll(p, o));
    m.on_progress(p);
    CHECK_EQ_STR(m.view().status, "Analysing: step 2 of 4, measuring the guitar bus.");
    View v = m.view();
    CHECK(v.state == State::Analysing && v.can_cancel_run && !v.can_close && !v.can_analyse && !v.can_choose_file);
    m.set_bus(1);   // locked while it runs
    CHECK(m.view().bus_index == 0);
    // The closed-loop match reports its pass and what is left.
    RunProgress it;
    it.step = 3;
    it.iteration = 7;
    it.has_residual = true;
    it.residual_db = 1.24;
    m.on_progress(it);
    CHECK_EQ_STR(m.view().status, "Analysing: iteration 7, residual 1.2 dB.");
    CHECK(m.view().iteration == 7 && m.view().residual == "1.2 dB" && m.view().stop_label == "Stop");
    r.cancel();
    CHECK(r.poll(p, o));
    m.finish(o);
    v = m.view();
    CHECK(v.state == State::IdleReady && !v.has_result);   // a cancelled run keeps nothing
    return 0;
}

int failures() {
    RebuildModel m = ready_model();
    FakeRebuildRunner r;
    r.outcome.kind = RunOutcome::Kind::Failed;
    r.outcome.message = "no signal on the bus";
    run(m, r);
    CHECK(m.view().state == State::Error);
    CHECK_EQ_STR(m.view().status, "Analysis failed: no signal on the bus");
    CHECK(m.view().can_analyse);

    r.outcome.kind = RunOutcome::Kind::Interrupted;
    run(m, r);
    CHECK_EQ_STR(m.view().status,
                 "Analysis interrupted: the analyser stopped before it wrote a result. Nothing was kept.");

    r.outcome.kind = RunOutcome::Kind::Proposal;
    r.outcome.proposal_json = "{\"schema\":\"nope\"}";
    run(m, r);
    CHECK(m.view().state == State::InvalidProposal && !m.view().has_result);
    CHECK(m.view().status.rfind("The analysis result was not valid: ", 0) == 0);

    r.outcome.kind = RunOutcome::Kind::RegionSilent;
    run(m, r);
    CHECK(m.view().state == State::RegionSilent);
    return 0;
}

int results() {
    RebuildModel m = ready_model();
    FakeRebuildRunner r;
    r.outcome = proposal_outcome(api::testing::fake_rebuild_proposal());
    run(m, r);
    View v = m.view();
    CHECK(v.state == State::ResultMatched && v.has_result && v.can_apply && v.within_tolerance);
    CHECK_EQ_STR(v.status, "Matched: every region within tolerance. The reference is approximate.");
    CHECK_EQ_STR(v.approximate, "The reference is a mix, so the target is approximate.");
    CHECK_EQ_STR(v.analyse_label, "Analyse again");
    CHECK_EQ_STR(v.tolerance_verdict, "Within tolerance");
    CHECK_EQ_STR(v.iterations_text, "37 iterations, stopped: within tolerance");
    CHECK(v.will_render_track && !v.apply_note.empty());
    CHECK_EQ_STR(v.eq_title.substr(0, 10), "EQ preview");   // the render holds the bells: not added

    // Outside tolerance: the verdict and a warning, and Apply stays enabled (owner, 2026-12-15).
    api::RebuildProposal out = api::testing::fake_rebuild_proposal();
    out.predicted.measure.curve.db[500] -= 4.0;   // 4 dB under the target at one fine point
    out.predicted.measure.band_db[3] = -5.0;      // and presence beyond its meter limit
    out.predicted.stop = api::RebuildStop::PrecisionExhausted;
    r.outcome = proposal_outcome(out);
    run(m, r);
    v = m.view();
    CHECK(v.state == State::ResultPartly && !v.within_tolerance && v.can_apply);
    CHECK(v.tolerance_verdict.rfind("Outside tolerance: fine residual", 0) == 0);
    CHECK(v.tolerance_verdict.find("Apply is still available") != std::string::npos);
    CHECK(v.status.rfind("Outside tolerance: fine residual", 0) == 0);
    CHECK_EQ_STR(v.iterations_text, "37 iterations, stopped: precision exhausted");
    CHECK(v.meters[3].verdict == Verdict::Beyond);

    api::RebuildProposal none = api::testing::fake_rebuild_proposal();
    none.corrective_eq.clear();
    none.layers.clear();
    none.render = api::RebuildRender{};
    r.outcome = proposal_outcome(none);
    run(m, r);
    v = m.view();
    CHECK(v.state == State::ResultNoChange && !v.can_apply && v.can_analyse);
    CHECK_EQ_STR(v.status, "No change needed: the guitar bus is within tolerance of the reference.");
    return 0;
}

int tolerance_is_chosen_before_analyse() {
    RebuildModel m = ready_model();
    CHECK(m.view().tolerance_db == 1.5 && m.view().tolerance_text == "1.50 dB");
    m.set_tolerance(0.1);    // below the contract's range: refused
    m.set_tolerance(7.0);    // above it
    CHECK(m.tolerance_db() == 1.5);
    m.set_tolerance(3.0);
    RebuildRequest req;
    CHECK(m.make_request(req) && req.tolerance_db == 3.0);
    FakeRebuildRunner r;
    api::RebuildProposal p = api::testing::fake_rebuild_proposal();
    p.tolerance_db = 3.0;
    r.outcome = proposal_outcome(p);
    run(m, r);
    CHECK(m.view().has_result);
    m.set_tolerance(2.0);    // the result was made against another tolerance
    CHECK(!m.view().has_result);
    CHECK(m.view().can_set_tolerance);
    return 0;
}

int apply_undo_stale_recording() {
    RebuildModel m = ready_model();
    FakeRebuildRunner r;
    r.outcome = proposal_outcome(api::testing::fake_rebuild_proposal());
    run(m, r);

    m.set_recording(true);
    View v = m.view();
    CHECK(v.state == State::RefusedRecording && !v.can_apply && v.has_result && v.can_analyse);
    CHECK_EQ_STR(v.status, "Stop the recording first. Guitar Rebuild does not change the session while a take records.");
    m.set_recording(false);
    CHECK(m.view().can_apply);

    m.on_applied();
    v = m.view();
    CHECK(v.state == State::Applied && v.can_undo && !v.can_apply);
    CHECK_EQ_STR(v.status, "Applied as one undo step. Undo restores the guitar bus and its sends.");
    CHECK(!m.request_undo(false));   // another edit came after
    v = m.view();
    CHECK(v.state == State::UndoRefused && !v.can_undo);
    CHECK_EQ_STR(v.status, "Undo is no longer this step. Undo the later edits first, one step at a time.");

    RebuildModel m2 = ready_model();
    run(m2, r);
    m2.on_applied();
    CHECK(m2.request_undo(true));
    m2.on_undone();
    CHECK(m2.view().state == State::ResultMatched && m2.view().can_apply);

    RebuildModel m3 = ready_model();
    run(m3, r);
    m3.on_apply_failed("session changed, suggest again", true, false);
    v = m3.view();
    CHECK(v.state == State::Stale && v.greyed && !v.can_apply && v.can_analyse);
    CHECK_EQ_STR(v.status, "The session changed after the analysis. Nothing was applied. Analyse again.");

    RebuildModel m4 = ready_model();
    run(m4, r);
    m4.on_apply_failed("Needs 1 free insert slot", false, false);
    CHECK(m4.view().state == State::ApplyRefused);
    CHECK_EQ_STR(m4.view().status, "Nothing was applied: Needs 1 free insert slot");
    return 0;
}

int a_change_clears_the_result() {
    RebuildModel m = ready_model();
    FakeRebuildRunner r;
    r.outcome = proposal_outcome(api::testing::fake_rebuild_proposal());
    run(m, r);
    CHECK(m.view().has_result);
    m.set_bus(1);   // the analysis is of one bus
    CHECK(!m.view().has_result && m.view().state == State::IdleReady);
    run(m, r);
    m.load_reference(reference());   // a new file clears region, result and proposal
    CHECK(!m.view().has_result && m.view().state == State::IdleNoRegion);
    return 0;
}

int analyser_missing() {
    RebuildModel m = ready_model();
    m.set_analyser_available(false);
    CHECK(m.view().state == State::NoAnalyzer && !m.view().can_analyse);
    RebuildRequest req;
    CHECK(!m.make_request(req));
    return 0;
}

}  // namespace

int main() {
    if (int rc = idle_states()) return rc;
    if (int rc = preselected_bus_and_reset()) return rc;
    if (int rc = reference_problems()) return rc;
    if (int rc = region_limits()) return rc;
    if (int rc = analysing_and_cancel()) return rc;
    if (int rc = failures()) return rc;
    if (int rc = results()) return rc;
    if (int rc = tolerance_is_chosen_before_analyse()) return rc;
    if (int rc = apply_undo_stale_recording()) return rc;
    if (int rc = a_change_clears_the_result()) return rc;
    if (int rc = analyser_missing()) return rc;
    return 0;
}
