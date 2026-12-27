// SPDX-License-Identifier: GPL-3.0-or-later
//
// Every state of docs/design/master-assistant-window.md section 4 on the
// view model: its status line (exact), the controls it leaves enabled, and
// what it shows. The model is driven the way the window drives it; no pixel
// is involved.
#include "master_test_support.h"

using namespace sonora::ui_master::test;
using sonora::analyze::MasterReport;

namespace {

MasterReport fix_report() {
    MasterReport r = matched_report();
    r.before = diagnosis(-18.4, -0.3, 0.5, 8, 7.4);  // band 8 is 250 Hz
    r.fix_in_mix = true;
    r.fix_in_mix_reason = "band 250 Hz is more than 6 dB off";
    return r;
}

MasterReport dense_report() {
    MasterReport r = matched_report();
    r.before = diagnosis(-9.0, -2.9, 0.5);  // PLR 6.1 dB
    r.fix_in_mix = true;
    r.fix_in_mix_reason = "the mix is already dense (peak to loudness 6.1 dB)";
    return r;
}

MasterReport crest_limit_report() {
    MasterReport r = matched_report();
    r.after = diagnosis(-13.9, -2.1, 0.4);
    r.cost.crest_after_db = 8.3;  // loss 5.9 of 6.0
    r.proposal.residuals = {residual("integrated_lufs", 1.9, 0.5, "short"), residual("crest_loss", 5.9, 6.0)};
    return r;
}

int no_source_and_empty() {
    Config c;
    MasterModel m(c);
    View v = m.view();
    CHECK(v.state == State::NoSource);
    CHECK_EQ_STR(v.status, "Choose the mix to analyse: a file of the master. Analysing changes nothing.");
    CHECK(v.enabled.choose_source && !v.enabled.analyse && v.enabled.target && v.enabled.cancel);
    // The cost panel is never absent: dashes for the chain, the service rows from the target.
    CHECK(v.cost.size() == 8);
    CHECK(v.cost[0].readout == "-" && v.cost[1].readout == "-" && v.cost[5].readout == "-");
    CHECK_EQ_STR(v.cost[6].label, "Services at -14 LUFS turn this master down 2.0 dB.");
    CHECK_EQ_STR(v.cost[7].label, "Album at -16 LUFS turns it down 4.0 dB.");

    m.set_source(mix_file("mix.wav", 90.0));
    v = m.view();
    CHECK(v.state == State::Empty && v.enabled.analyse);
    CHECK_EQ_STR(v.status, "Analyse the mix to see where it stands. Analysing changes nothing.");
    CHECK(v.source_name == "mix.wav" && v.destination == "sonora");
    CHECK_EQ_STR(v.target_text, "Integrated -12.0 LUFS    True peak ceiling -2.0 dBTP");
    return 0;
}

int no_audio() {
    MasterModel m = ready_model();
    ui_tone_match::ReferenceInfo silent = mix_file("quiet.wav", 30.0);
    silent.block_energy.assign(300, 0.0);
    m.set_source(silent);
    View v = m.view();
    CHECK(v.state == State::NoAudio && v.held && !v.enabled.analyse);
    CHECK_EQ_STR(v.status, "The mix has no audio to analyse. Bounce a mix to the master first.");
    ui_tone_match::ReferenceInfo bad;
    bad.ok = false;
    m.set_source(bad);
    CHECK_EQ_STR(m.view().status, "This file cannot be read as audio.");
    return 0;
}

int region_scope() {
    MasterModel m = ready_model();
    m.set_scope_region(true);
    View v = m.view();
    CHECK(v.state == State::NoRegion && !v.enabled.analyse && v.region_text == "no region");
    CHECK_EQ_STR(v.status, "Mark a region of the file, or choose Whole song.");
    m.set_region(10.0, 120.0);  // past the end of a 90 s file
    CHECK(m.state() == State::NoRegion);
    m.set_region(10.0, 70.0);
    CHECK(m.state() == State::Empty);
    MasterRequest r;
    CHECK(m.make_request(r) && r.have_region && r.region_start_s == 10.0 && r.region_end_s == 70.0);
    m.set_scope_region(false);
    CHECK(m.make_request(r) && !r.have_region);
    return 0;
}

int reference_curve() {
    MasterModel m = ready_model();
    m.set_curve_reference(true);
    View v = m.view();
    CHECK(v.state == State::NoReference && v.enabled.analyse);  // information, not an error
    CHECK_EQ_STR(v.status, "No reference file: the Sonora curve is used.");
    CHECK_EQ_STR(v.curve_text, "Curve: Sonora");

    ui_tone_match::ReferenceInfo bad;
    bad.ok = false;
    bad.name = "x.wav";
    m.set_reference(bad);
    v = m.view();
    CHECK(v.state == State::RefUnreadable && !v.enabled.analyse && v.held);
    CHECK_EQ_STR(v.status, "This file cannot be read as audio. The Sonora curve is not used in its place.");

    m.set_reference(mix_file("short.wav", 8.0));
    CHECK(m.state() == State::RefTooShort);
    CHECK_EQ_STR(m.view().status, "The reference is shorter than 10 s.");

    m.set_reference(mix_file("ref.wav", 40.0));
    v = m.view();
    CHECK(v.state == State::Empty && v.curve_reference);
    CHECK_EQ_STR(v.curve_text, "Curve: reference, ref.wav");
    // The bass follows a reference; on the Sonora curve it is kept, unless told.
    CHECK_EQ_STR(v.low_end, "curve");
    MasterModel own{Config{}};
    CHECK_EQ_STR(own.view().low_end, "keep");
    own.set_low_end(sonora::analyze::MasterLowEnd::More);
    CHECK_EQ_STR(own.view().low_end, "more");
    MasterRequest r;
    CHECK(m.make_request(r) && r.curve_path == "/mix/ref.wav");  // the name goes through verbatim
    m.set_curve_reference(false);
    CHECK(m.make_request(r) && r.curve_path.empty());
    return 0;
}

int analysing_phases() {
    MasterModel m = ready_model();
    m.begin_run();
    View v = m.view();
    CHECK(v.state == State::Analysing && v.show_progress && v.phase == 1);
    CHECK_EQ_STR(v.status, "Reading the mix and measuring it. No network.");
    CHECK(v.enabled.stop && !v.enabled.analyse && !v.enabled.apply && !v.enabled.cancel && !v.enabled.close);
    CHECK(!v.enabled.target && !v.enabled.scope && !v.enabled.curve && !v.enabled.choose_source);

    RunProgress p;
    p.known = true;
    p.evaluation = 132;
    p.budget = 300;
    m.on_progress(p);
    v = m.view();
    CHECK(v.phase == 2);
    CHECK_EQ_STR(v.progress_text, "2 of 3 Searching  132 / 300");
    CHECK_EQ_STR(v.status, "Searching: 132 of 300 evaluations. The chain is shown when the search ends.");
    CHECK(v.progress_fraction > 0.43 && v.progress_fraction < 0.45);
    // No chain is shown before the search ends: the analyzer streams no residuals.
    CHECK(v.cards.empty() && !v.has_diagnosis);

    p.evaluation = 300;
    m.on_progress(p);
    v = m.view();
    CHECK(v.phase == 3);
    CHECK_EQ_STR(v.progress_text, "3 of 3 Checking");
    CHECK_EQ_STR(v.status, "Checking the whole song against the target.");

    // A setter during a run changes nothing.
    m.set_destination(analyze::MasterDestination::Broadcast);
    CHECK(m.view().destination == "sonora");
    return 0;
}

int matched_shows_everything() {
    MasterModel m = ready_model();
    run_to(m, report_outcome(matched_report()));
    View v = m.view();
    CHECK(v.state == State::Matched && v.has_diagnosis);
    CHECK_EQ_STR(v.status, "Matched: every measure within tolerance.");
    CHECK(v.enabled.apply && v.enabled.analyse && v.enabled.cancel && !v.enabled.stop);
    CHECK(v.tiles.size() == 4 && v.bands.size() == 27 && v.cards.size() == 4 && v.stereo.size() == 3);
    CHECK_EQ_STR(v.tiles[0].value, "-18.4 LUFS");
    CHECK_EQ_STR(v.tiles[0].caption, "6.4 dB to target");
    CHECK(v.tiles[0].tone == Tone::Beyond && v.tiles[0].chip == "BEYOND");
    CHECK_EQ_STR(v.tiles[1].caption, "over ceiling by 1.7 dB");  // -0.3 dBTP against a -2.0 ceiling
    CHECK(v.tiles[1].tone == Tone::Beyond && v.tiles[1].chip == "BEYOND");
    CHECK(v.tiles[2].chip.empty() && v.tiles[3].chip.empty());  // information, no verdict
    return 0;
}

int cost_panel_and_crest_two_numbers() {
    MasterModel m = ready_model();
    run_to(m, report_outcome(matched_report()));
    View v = m.view();
    CHECK_EQ_STR(v.cost[0].readout, "peak 3.1 dB   average 1.2 dB");
    CHECK_EQ_STR(v.cost[1].readout, "before 14.2  after 9.1 dB  loss 5.1 of 6.0 dB limit");
    CHECK_EQ_STR(v.cost[2].label, "Needed for target (estimated)");
    CHECK_EQ_STR(v.cost[2].readout, "5.1 dB (limit 6.0 dB)");
    CHECK(v.cost[2].tone == Tone::Within);
    CHECK_EQ_STR(v.cost[3].readout, "5.1 dB");
    CHECK(v.cost[3].tone == Tone::Within);
    CHECK_EQ_STR(v.cost[4].readout, "9.8 -> 8.4 LU (information)");
    CHECK(v.cost[4].chip.empty());  // LRA has no tolerance, so no chip
    CHECK_EQ_STR(v.cost[5].readout, "0.4 dB of 1.0 dB");
    CHECK_EQ_STR(v.dynamic_line, "You pay 5.1 dB of crest for a level that streaming services turn down 2.0 dB.");

    // The target asks for more crest than the limit: the first number is red.
    MasterModel c = ready_model();
    run_to(c, report_outcome(crest_limit_report()));
    v = c.view();
    CHECK(v.state == State::CrestLimit);
    CHECK_EQ_STR(v.status, "Partly matched: loudness is short by 1.9 LU. The crest limit holds.");
    CHECK_EQ_STR(v.cost[2].readout, "7.8 dB (limit 6.0 dB)");
    CHECK(v.cost[2].tone == Tone::Beyond && v.cost[2].chip == "BEYOND");
    CHECK_EQ_STR(v.cost[3].readout, "5.9 dB");
    CHECK(v.cost[3].tone == Tone::Close);  // within 0.5 dB of the limit
    CHECK(v.enabled.apply);
    return 0;
}

int service_rows_follow_the_target() {
    MasterModel m = ready_model();
    m.set_destination(analyze::MasterDestination::Streaming);
    View v = m.view();
    CHECK_EQ_STR(v.cost[6].label, "Services at -14 LUFS: no turn-down at this target.");
    CHECK_EQ_STR(v.cost[7].label, "Album at -16 LUFS turns it down 2.0 dB.");
    m.set_destination(analyze::MasterDestination::Broadcast);
    CHECK_EQ_STR(m.view().cost[7].label, "Album at -16 LUFS: no turn-down at this target.");
    return 0;
}

int partly_matched_names_its_red_rows() {
    MasterReport r = matched_report();
    r.proposal.residuals = {residual("integrated_lufs", 0.1, 0.5), residual("true_peak", 0.5, 0.1, "over by 0.5"),
                            residual("band_core", 2.0, 1.5, "250 Hz is 2.0 dB high")};
    MasterModel m = ready_model();
    run_to(m, report_outcome(r));
    View v = m.view();
    CHECK(v.state == State::PartlyMatched);
    CHECK_EQ_STR(v.status, "Partly matched: 1 measure red. Each red row says why.");
    CHECK(v.measures.size() == 3 && v.measures[1].tone == Tone::Beyond && v.measures[2].tone == Tone::Close);
    CHECK_EQ_STR(v.measures[1].note, "over by 0.5");
    CHECK(v.measures[0].note.empty());  // a green row has no reason to give
    CHECK(v.enabled.apply);
    return 0;
}

int budget_reached() {
    MasterReport r = matched_report();
    r.stopped_at_budget = true;
    r.evaluations = 300;
    MasterModel m = ready_model();
    RunProgress p;
    p.known = true;
    p.evaluation = 300;
    p.budget = 300;
    run_to(m, report_outcome(r), p);
    CHECK(m.state() == State::BudgetReached);
    CHECK_EQ_STR(m.view().status, "Stopped at budget: 300 of 300 evaluations. Best chain found; not converged.");
    CHECK(m.view().enabled.apply);
    return 0;
}

int fix_in_the_mix() {
    MasterModel m = ready_model(false, false);
    run_to(m, report_outcome(fix_report()));
    View v = m.view();
    CHECK(v.state == State::FixInMix && v.held && v.show_fix);
    CHECK_EQ_STR(v.status,
                 "Fix in the mix: 250 Hz is 7.4 dB too much. A master chain cannot fix this without harm. No chain "
                 "is offered.");
    CHECK_EQ_STR(v.fix_title, "FIX IN THE MIX");
    CHECK_EQ_STR(v.fix_reason, "250 Hz is 7.4 dB too much on the master.");
    CHECK(v.cards.empty() && v.measures.empty());  // no chain is offered
    CHECK(!v.enabled.apply && !v.enabled.ab && v.enabled.analyse && v.enabled.cancel);
    CHECK(!v.enabled.open_mix_balance);  // the window does not exist in this build
    CHECK_EQ_STR(v.mix_balance_tip, "Mix Balance is not in this build.");
    CHECK(v.bands[8].fix_in_mix && v.bands[8].tone == Tone::Beyond && !v.bands[8].has_before);
    CHECK_EQ_STR(v.worst_band, "Worst: 250 Hz, 7.4 dB too much");

    MasterModel with = ready_model(false, true);
    run_to(with, report_outcome(fix_report()));
    CHECK(with.view().enabled.open_mix_balance && with.view().mix_balance_tip.empty());
    return 0;
}

int fix_in_the_mix_lists_every_reason() {
    MasterReport r = fix_report();
    r.before.low_side_db = 2.0;
    r.before.correlation = -0.2;
    MasterModel m = ready_model();
    run_to(m, report_outcome(r));
    View v = m.view();
    CHECK(v.state == State::FixInMix && v.fix_more.size() == 2);
    CHECK_EQ_STR(v.fix_more[0], "the low end carries more side energy than mid");
    CHECK_EQ_STR(v.fix_more[1], "stereo correlation is negative");
    CHECK_EQ_STR(v.stereo[1].chip, "FIX IN MIX");
    CHECK(v.stereo[0].tone == Tone::Beyond);  // correlation below its floor
    return 0;
}

int already_dense() {
    MasterModel m = ready_model(false, true);
    run_to(m, report_outcome(dense_report()));
    View v = m.view();
    CHECK(v.state == State::AlreadyDense && v.held && v.show_fix);
    CHECK_EQ_STR(v.status,
                 "Fix in the mix: the master is already dense (PLR 6.1 dB, under 8 dB). Nothing is left to trade for "
                 "loudness.");
    CHECK(v.cards.size() == 4 && v.cards[0].ghosted && v.cards[3].ghosted);  // a report only
    CHECK(!v.enabled.apply && v.enabled.open_mix_balance);
    return 0;
}

int cancelled_interrupted_error() {
    MasterModel m = ready_model();
    RunOutcome o;
    o.kind = RunOutcome::Kind::Cancelled;
    run_to(m, o);
    View v = m.view();
    CHECK(v.state == State::Cancelled && v.cards.empty() && !v.has_diagnosis && v.enabled.analyse);
    CHECK_EQ_STR(v.status, "Search stopped. No chain kept. The master is unchanged.");
    CHECK(v.cost[0].readout == "-");  // nothing kept

    o.kind = RunOutcome::Kind::Interrupted;
    run_to(m, o);
    v = m.view();
    CHECK(v.state == State::Interrupted && v.held && v.enabled.analyse);
    CHECK_EQ_STR(v.status, "Analysis interrupted: the analyzer stopped before it wrote a report. No chain kept.");

    o.kind = RunOutcome::Kind::Failed;
    o.message = "mix.wav: read error";
    run_to(m, o);
    v = m.view();
    CHECK(v.state == State::Error && v.held && v.enabled.analyse && v.enabled.cancel);
    CHECK_EQ_STR(v.status, "Master assistant failed: mix.wav: read error");
    return 0;
}

int edited_after_the_proposal() {
    MasterModel m = ready_model();
    run_to(m, report_outcome(matched_report()));
    CHECK(!m.edit_param(0, "no_such_param", 1.0));
    CHECK(!m.edit_param(9, "bell1_gain", 1.0));
    CHECK(m.state() == State::Matched);
    CHECK(m.edit_param(0, "bell1_gain", -2.0));
    View v = m.view();
    CHECK(v.state == State::Edited);
    CHECK_EQ_STR(v.status, "Edited after the proposal: the verdicts are from the search, not from your edit.");
    CHECK(v.cards[0].edited && !v.cards[3].edited && v.enabled.apply && v.enabled.ab == false);
    // What Apply writes is the edit; the verdicts are still the search's.
    CHECK(m.report().proposal.steps[0].params[2].value == -2.0);
    CHECK(m.report().proposal.residuals.size() == 4);
    return 0;
}

int applied_closes_the_loop() {
    MasterModel m = ready_model();
    m.mark_applied();  // nothing to apply yet: no effect
    CHECK(m.state() == State::Empty);
    run_to(m, report_outcome(matched_report()));
    m.mark_applied();
    View v = m.view();
    CHECK(v.state == State::Applied);
    CHECK_EQ_STR(v.status, "Applied as one undo step. Undo restores the Master chain exactly.");
    CHECK_EQ_STR(v.applied_label, "Master Assistant: Sonora -12");
    CHECK(v.enabled.close && v.enabled.open_master_strip && !v.enabled.apply && !v.enabled.analyse &&
          !v.enabled.cancel);
    // A new file starts a new pass.
    m.set_source(mix_file("other.wav", 60.0));
    CHECK(m.state() == State::Empty && m.view().cards.empty());
    return 0;
}

int an_input_change_drops_the_result() {
    MasterModel m = ready_model();
    run_to(m, report_outcome(matched_report()));
    m.set_destination(analyze::MasterDestination::Streaming);
    View v = m.view();
    CHECK(v.state == State::Empty && v.cards.empty() && !v.has_diagnosis && v.cost[0].readout == "-");
    CHECK(v.lufs == -14.0 && v.ceiling_dbtp == -1.0 && v.destination == "streaming");

    run_to(m, report_outcome(matched_report()));
    m.set_scope_region(true);
    CHECK(m.state() == State::NoRegion);
    return 0;
}

int custom_target_bounds_and_rounding() {
    MasterModel m = ready_model();
    CHECK(m.set_custom(-9.3, -1.04));
    View v = m.view();
    CHECK(v.destination == "custom" && v.lufs == -9.5 && std::fabs(v.ceiling_dbtp + 1.0) < 1e-9);
    CHECK(!m.set_custom(-4.0, -1.0));   // louder than -6
    View held = m.view();
    CHECK(held.held);
    CHECK_EQ_STR(held.status, "Custom target: -30.0 to -6.0 LUFS and -3.0 to -0.1 dBTP.");
    CHECK(m.view().lufs == -9.5);       // the refused figure changed nothing
    CHECK(!m.set_custom(-12.0, 0.0));   // a ceiling of 0 is not a safe ceiling
    CHECK(m.set_custom(-30.0, -3.0));
    CHECK(m.view().held == false);
    // A preset holds exactly its row.
    m.set_destination(analyze::MasterDestination::Album);
    CHECK(m.view().lufs == -16.0 && m.view().ceiling_dbtp == -1.0);
    MasterRequest r;
    CHECK(m.make_request(r) && r.target.destination == analyze::MasterDestination::Album);
    return 0;
}

int ab_is_never_unmatched() {
    MasterModel off = ready_model(false);
    run_to(off, report_outcome(matched_report()));
    View v = off.view();
    CHECK(!v.enabled.ab && !v.matched_badge);
    CHECK(v.ab_note.find("unmatched listening is not offered") != std::string::npos);
    off.set_ab_after(true);
    CHECK(!off.view().ab_after);  // no switch exists to hear B without a match
    CHECK_EQ_STR(v.gain_text, "A matched A/B would turn the louder side down 1.2 dB.");

    MasterModel on = ready_model(true);
    run_to(on, report_outcome(matched_report()));
    v = on.view();
    CHECK(v.enabled.ab && v.matched_badge && v.ab_note.empty());
    CHECK_EQ_STR(v.gain_text, "Louder side turned down 1.2 dB");
    on.set_ab_after(true);
    CHECK(on.view().ab_after);

    MasterReport equal = matched_report();
    equal.matched_ab_gain_db = 0.0;
    MasterModel eq = ready_model(true);
    run_to(eq, report_outcome(equal));
    CHECK_EQ_STR(eq.view().gain_text, "Levels already equal: 0.0 dB");
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += no_source_and_empty();
    failed += no_audio();
    failed += region_scope();
    failed += reference_curve();
    failed += analysing_phases();
    failed += matched_shows_everything();
    failed += cost_panel_and_crest_two_numbers();
    failed += service_rows_follow_the_target();
    failed += partly_matched_names_its_red_rows();
    failed += budget_reached();
    failed += fix_in_the_mix();
    failed += fix_in_the_mix_lists_every_reason();
    failed += already_dense();
    failed += cancelled_interrupted_error();
    failed += edited_after_the_proposal();
    failed += applied_closes_the_loop();
    failed += an_input_change_drops_the_result();
    failed += custom_target_bounds_and_rounding();
    failed += ab_is_never_unmatched();
    if (failed == 0) std::puts("test_ui_master_assistant_states: all passed");
    return failed == 0 ? 0 : 1;
}
