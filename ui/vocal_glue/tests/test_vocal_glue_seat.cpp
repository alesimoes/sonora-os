// SPDX-License-Identifier: GPL-3.0-or-later
//
// Every state of the Seat tab (spec 4.1): the reference and its region, the
// analysis, nine feature rows judged by the analyzer's verdicts, the proposal
// blocks with their default checks, edits, and what is honestly not offered
// (A/B, bus ducking).
#include "vocal_glue_test_support.h"

using namespace sonora::ui_vocal_glue;
using namespace sonora::ui_vocal_glue::test;
namespace analyze = sonora::analyze;
namespace ui_tone_match = sonora::ui_tone_match;

namespace {

SeatConfig config() {
    SeatConfig c;
    c.lead_name = "Lead Vox";
    c.bed_tracks = 23;
    c.free_slots = 10;
    c.track_names = {{"11", "Guitar 1"}, {"12", "Keys"}};
    return c;
}

SeatModel analysed(bool within = true) {
    SeatModel m(config());
    m.begin_run();
    m.finish(seat_outcome(seat_report(within)));
    return m;
}

const BlockView* block(const SeatView& v, const std::string& id) {
    for (const auto& g : v.groups)
        for (const auto& b : g.blocks)
            if (b.id == id) return &b;
    return nullptr;
}

int empty_and_ready_states() {
    SeatModel e(SeatConfig{});
    CHECK(e.view().state == SeatState::Empty);
    CHECK_EQ_STR(e.view().status, "Select a vocal track to start.");
    CHECK(!e.view().enabled.analyse && e.view().enabled.choose_track && e.view().enabled.help);

    SeatModel m(config());
    SeatView v = m.view();
    CHECK(v.state == SeatState::NoReference);
    CHECK_EQ_STR(v.status, "No reference: the session's own bed is used.");
    CHECK_EQ_STR(v.reference_name, "none (optional)");
    CHECK_EQ_STR(v.bed_text, "23 tracks, summed as the mix plays now, offline");
    CHECK(v.enabled.analyse && v.enabled.choose_reference && !v.enabled.apply && !v.enabled.ab);
    CHECK(v.features.empty() && v.groups.empty());
    return 0;
}

int reference_states() {
    SeatModel m(config());
    ui_tone_match::ReferenceInfo bad;
    bad.ok = false;
    bad.name = "broken.wav";
    m.load_reference(bad);
    SeatView v = m.view();
    CHECK(v.state == SeatState::ReferenceInvalid);
    CHECK_EQ_STR(v.status, "This file cannot be read as audio.");
    CHECK_EQ_STR(v.reference_name, "broken.wav");  // the name is kept, verbatim
    CHECK(v.alarm && v.held && !v.enabled.analyse && v.enabled.choose_reference);

    m.load_reference(make_ref(6.0));
    v = m.view();
    CHECK(v.state == SeatState::ReferenceTooShort);
    CHECK_EQ_STR(v.status, "The reference is shorter than 10 s.");
    CHECK(!v.enabled.analyse);

    m.load_reference(make_ref(60.0));
    v = m.view();
    CHECK(v.state == SeatState::NoRegion);
    CHECK(v.region_suggested && !v.region_confirmed && v.enabled.use_region && !v.enabled.analyse);
    m.use_region();
    v = m.view();
    CHECK(v.state == SeatState::Ready);
    CHECK_EQ_STR(v.status, "Ready. Analysis is offline. Your vocal is not changed.");
    CHECK(v.enabled.analyse && v.region_confirmed);
    CHECK_EQ_STR(v.region_text, "Reference region 20.0 s  (0.0 to 20.0 s)");

    m.load_reference(make_ref(60.0, 44100.0));
    m.use_region();
    CHECK(m.view().state == SeatState::RateConverted);
    CHECK_EQ_STR(m.view().status, "Analysed at 48 kHz: the file is converted for the analysis.");
    CHECK(m.view().enabled.analyse);

    m.load_reference(make_ref(60.0, 48000.0, 0.0));
    m.use_region();
    CHECK(m.view().state == SeatState::RegionSilent);
    CHECK_EQ_STR(m.view().status, "The region has no signal. Mark another region.");
    CHECK(!m.view().enabled.analyse && m.view().enabled.suggest);
    return 0;
}

int region_handles_stay_inside_their_limits() {
    SeatModel m(config());
    m.load_reference(make_ref(60.0));
    m.drag_start(0.0);
    m.drag_end(59.0);
    SeatView v = m.view();
    CHECK(v.region_end_s - v.region_start_s <= 30.0 + 1e-9);
    m.drag_end(m.view().region_start_s + 1.0);
    v = m.view();
    CHECK(v.region_end_s - v.region_start_s >= 10.0 - 1e-9);
    return 0;
}

int the_request_names_the_reference_only_when_there_is_one() {
    SeatModel m(config());
    JobRequest r;
    CHECK(m.make_request(r, "/sessions/s1", "7"));
    CHECK(r.kind == JobRequest::Kind::Seat && r.reference_path.empty() && r.track_id == "7");
    m.load_reference(make_ref(60.0));
    CHECK(!m.make_request(r, "/sessions/s1", "7"));  // region not confirmed
    m.use_region();
    m.set_isolation_on(true);
    CHECK(m.make_request(r, "/sessions/s1", "7"));
    CHECK_EQ_STR(r.reference_path, "/refs/my-reference-file.wav");
    CHECK(r.isolate && r.region_end_s > r.region_start_s);
    return 0;
}

int analysing_allows_only_stop() {
    SeatModel m(config());
    m.begin_run();
    JobProgress p;
    p.known = true;
    p.evaluation = 120;
    p.budget = 300;
    m.on_progress(p);
    const SeatView v = m.view();
    CHECK(v.state == SeatState::Analysing);
    CHECK(v.show_progress && v.evaluation == 120 && v.budget == 300);
    CHECK_EQ_STR(v.progress_text, "Evaluations 120 / 300");
    CHECK(v.enabled.stop && !v.enabled.analyse && !v.enabled.choose_track && !v.enabled.apply && !v.enabled.close);
    return 0;
}

int converged_shows_nine_rows_all_within() {
    SeatModel m = analysed(true);
    const SeatView v = m.view();
    CHECK(v.state == SeatState::Converged);
    CHECK_EQ_STR(v.status, "Matched: every judged feature within tolerance.");
    CHECK(v.features.size() == 9);
    CHECK(v.judged_count == 8 && v.within_count == 8);  // ducking is off, not judged
    const FeatureRowView& duck = v.features[8];
    CHECK_EQ_STR(duck.readout, "off, not judged");
    CHECK(!duck.judged && duck.word.empty());
    const FeatureRowView& vb = v.features[0];
    CHECK_EQ_STR(vb.name, "Vocal to bed");
    CHECK_EQ_STR(vb.readout, "+2.4 LU");
    CHECK_EQ_STR(vb.target, "+2 +/- 1 LU");
    CHECK_EQ_STR(vb.word, "WITHIN");
    CHECK_EQ_STR(v.features[2].target, "<= 4 dB");
    CHECK_EQ_STR(v.features[5].target, "8 to 14 dB");
    CHECK_EQ_STR(v.features[2].rule, "ceiling 4 dB: amber up to 8 dB");
    CHECK(v.enabled.apply && v.enabled.edit && !v.enabled.ab);
    return 0;
}

int partly_matched_counts_features_beyond_tolerance() {
    SeatModel m = analysed(false);
    const SeatView v = m.view();
    CHECK(v.state == SeatState::PartlyMatched);
    CHECK_EQ_STR(v.status,
                 "Partly matched: 1 feature beyond tolerance. Residuals show what the chain cannot reach.");
    CHECK(v.features[2].tone == Tone::Close && v.features[2].word == "CLOSE");
    CHECK(v.features[2].fill > 0.6 && v.features[2].fill < 0.7);  // 1.2 / 8, past the tick, amber
    CHECK(v.within_count == 7 && v.judged_count == 8);
    return 0;
}

int an_unmeasured_feature_is_never_a_zero() {
    analyze::SeatReport r = seat_report();
    r.after.sibilance_db.valid = false;
    SeatModel m(config());
    m.begin_run();
    m.finish(seat_outcome(r));
    const FeatureRowView& s = m.view().features[4];
    CHECK_EQ_STR(s.readout, "not measured");
    CHECK(!s.judged && s.word.empty() && s.tone == Tone::None);
    CHECK(m.view().judged_count == 7);
    return 0;
}

int the_analyzers_note_is_printed_as_given() {
    analyze::SeatReport r = seat_report(false);
    analyze::FeatureResidual note;
    note.family = "seat";
    note.value = "masking_loss_db";
    note.distance = 1.2;
    note.tolerance = 4.0;
    note.verdict = analyze::Verdict::Green;
    note.note = "the bed is dense around 3 kHz";
    r.proposal.chain.residuals.push_back(note);
    SeatModel m(config());
    m.begin_run();
    m.finish(seat_outcome(r));
    CHECK_EQ_STR(m.view().features[2].note, "the bed is dense around 3 kHz");
    return 0;
}

int budget_reached() {
    analyze::SeatReport r = seat_report();
    r.stopped_at_budget = true;
    r.evaluations = r.budget = 300;
    SeatModel m(config());
    m.begin_run();
    m.finish(seat_outcome(r));
    CHECK(m.view().state == SeatState::BudgetReached);
    CHECK_EQ_STR(m.view().status, "Stopped at budget: 300 of 300 evaluations. Best proposal found; not converged.");
    CHECK(m.view().enabled.apply);
    return 0;
}

int the_proposal_has_the_specs_default_checks() {
    SeatModel m = analysed();
    const SeatView v = m.view();
    CHECK(v.groups.size() == 4);
    CHECK_EQ_STR(v.groups[0].title, "VOCAL CHAIN");
    CHECK_EQ_STR(v.groups[1].title, "SENDS (new aux returns)");
    CHECK(block(v, "eq")->checked && block(v, "deesser")->checked && block(v, "compressor")->checked);
    CHECK(block(v, "saturator")->checked && !block(v, "vocal_balance")->checked && block(v, "vocal_balance")->optional);
    CHECK(block(v, "aux.reverb")->checked && !block(v, "aux.delay")->checked);
    CHECK(block(v, "cut.1")->checked && block(v, "cut.2")->checked);
    CHECK_EQ_STR(block(v, "eq")->summary, "HPF 80 Hz   Bell 1 -2.0 dB   Air +1.5 dB");
    CHECK_EQ_STR(block(v, "aux.reverb")->summary, "pre-delay 10 ms   decay 1.1 s   send -18.0 dB");
    CHECK_EQ_STR(block(v, "cut.1")->name, "Guitar 1");
    CHECK_EQ_STR(block(v, "cut.1")->summary, "bell 2800 Hz   -2.0 dB   Q 1.4");
    CHECK(v.checked_count == 7 && v.block_count == 9);
    CHECK_EQ_STR(v.apply_label, "Apply 7");
    return 0;
}

int the_bus_ducking_is_not_applied_and_says_so() {
    SeatModel m = analysed();
    SeatView v = m.view();
    const GroupView& duck = v.groups[3];
    CHECK(!duck.enabled && duck.blocks.empty());
    CHECK_EQ_STR(duck.note, "Not needed: masking loss 3.0 dB is under 4 dB.");

    analyze::SeatReport r = seat_report(false);
    r.proposal.chain.steps.push_back(step(analyze::StepTarget::Bus, "compressor", {{"threshold", -24}}, "instruments"));
    SeatModel n(config());
    n.begin_run();
    n.finish(seat_outcome(r));
    v = n.view();
    const BlockView* d = block(v, "bus.duck");
    CHECK(d && !d->checked && !d->enabled && !d->note.empty());
    CHECK(!n.set_checked("bus.duck", true));
    for (const auto& s : n.selected_proposal().chain.steps) CHECK(s.target != analyze::StepTarget::Bus);
    return 0;
}

int unchecking_changes_what_apply_writes() {
    SeatModel m = analysed();
    CHECK(m.set_checked("saturator", false) && m.set_checked("cut.2", false) && m.set_checked("aux.delay", true));
    const auto sel = m.selected_proposal();
    CHECK(sel.chain.steps.size() == 5);  // eq, deesser, compressor, reverb, delay
    CHECK(sel.bed_cuts.size() == 1 && sel.bed_cuts[0].track_id == "11");
    CHECK_EQ_STR(m.view().apply_label, "Apply 6");
    CHECK(m.view().groups[0].partial);
    for (const char* id : {"eq", "deesser", "compressor", "aux.reverb", "aux.delay", "cut.1"}) m.set_checked(id, false);
    CHECK(!m.view().enabled.apply);  // nothing checked: nothing to apply
    CHECK(!m.set_checked("no_such_block", true));
    return 0;
}

int an_edit_marks_the_block_and_the_state() {
    SeatModel m = analysed();
    CHECK(m.edit_param("deesser", "range", 8.0));
    CHECK(m.edit_param("eq", "bell1_gain", -99.0));  // clamps to the descriptor's range
    SeatView v = m.view();
    CHECK(v.state == SeatState::Edited);
    CHECK_EQ_STR(v.status, "Edited after the analysis: the residuals are from the search, not from your edit.");
    CHECK(block(v, "deesser")->edited && !block(v, "compressor")->edited);
    CHECK(m.proposal().chain.steps[0].params[2].value == -24.0);
    CHECK_EQ_STR(block(v, "deesser")->summary, "6500 Hz   -30.0 dB   range 8.0 dB");
    CHECK(v.enabled.apply);
    CHECK(!m.edit_param("deesser", "no_such_param", 1.0));
    const auto sections = m.sections("eq");
    CHECK(sections.size() == 3 && sections[0].name == "High-pass" && sections[1].name == "Bell 1" &&
          sections[2].name == "Air shelf");
    CHECK(m.sections("vocal_balance").empty());  // no known cells: nothing drawn
    return 0;
}

int not_enough_slots_refuses_apply() {
    SeatConfig c = config();
    c.free_slots = 2;
    SeatModel m(c);
    m.begin_run();
    m.finish(seat_outcome(seat_report()));
    const SeatView v = m.view();
    CHECK(v.state == SeatState::NotEnoughSlots);
    CHECK_EQ_STR(v.status, "Needs 4 free insert slots on Lead Vox; it has 2.");
    CHECK(v.alarm && v.held && !v.enabled.apply && v.enabled.edit);
    m.set_checked("saturator", false);
    m.set_checked("compressor", false);
    CHECK(m.view().state == SeatState::Converged && m.view().enabled.apply);
    return 0;
}

int cancel_interrupt_and_error_keep_no_proposal() {
    SeatModel m(config());
    m.begin_run();
    JobOutcome o;
    o.kind = JobOutcome::Kind::Cancelled;
    m.finish(o);
    SeatView v = m.view();
    CHECK(v.state == SeatState::Cancelled);
    CHECK_EQ_STR(v.status, "Analysis stopped. No proposal kept. Your session is unchanged.");
    CHECK(v.groups.empty() && v.enabled.analyse && !v.enabled.apply);

    m.begin_run();
    o.kind = JobOutcome::Kind::Interrupted;
    m.finish(o);
    CHECK(m.view().state == SeatState::Interrupted);
    CHECK_EQ_STR(m.view().status,
                 "Analysis interrupted: the analyzer stopped before it wrote a report. No proposal kept.");

    m.begin_run();
    o.kind = JobOutcome::Kind::Failed;
    o.message = "vocalglue: seat: not implemented";
    m.finish(o);
    v = m.view();
    CHECK(v.state == SeatState::Error && v.alarm);
    CHECK_EQ_STR(v.status, "Analysis failed: vocalglue: seat: not implemented");
    CHECK(v.groups.empty() && v.enabled.analyse && !v.enabled.apply);
    return 0;
}

int applied_is_final_until_the_next_analysis() {
    SeatModel m = analysed();
    m.mark_applied();
    SeatView v = m.view();
    CHECK(v.state == SeatState::Applied);
    CHECK_EQ_STR(v.status, "Applied as one undo step. Undo restores the session.");
    CHECK(v.enabled.open_insert_panel && v.enabled.close && !v.enabled.apply && !v.enabled.edit);
    CHECK(!m.set_checked("eq", false) && !m.edit_param("eq", "hpf_freq", 90.0));
    m.begin_run();
    CHECK(m.view().state == SeatState::Analysing);
    return 0;
}

int ab_is_off_and_says_why() {
    SeatModel m = analysed();
    const SeatView v = m.view();
    CHECK(!v.enabled.ab && !v.ab_note.empty() && v.gain_text.empty());
    return 0;
}

}  // namespace

int main() {
    int rc = 0;
    rc |= empty_and_ready_states();
    rc |= reference_states();
    rc |= region_handles_stay_inside_their_limits();
    rc |= the_request_names_the_reference_only_when_there_is_one();
    rc |= analysing_allows_only_stop();
    rc |= converged_shows_nine_rows_all_within();
    rc |= partly_matched_counts_features_beyond_tolerance();
    rc |= an_unmeasured_feature_is_never_a_zero();
    rc |= the_analyzers_note_is_printed_as_given();
    rc |= budget_reached();
    rc |= the_proposal_has_the_specs_default_checks();
    rc |= the_bus_ducking_is_not_applied_and_says_so();
    rc |= unchecking_changes_what_apply_writes();
    rc |= an_edit_marks_the_block_and_the_state();
    rc |= not_enough_slots_refuses_apply();
    rc |= cancel_interrupt_and_error_keep_no_proposal();
    rc |= applied_is_final_until_the_next_analysis();
    rc |= ab_is_off_and_says_why();
    return rc;
}
