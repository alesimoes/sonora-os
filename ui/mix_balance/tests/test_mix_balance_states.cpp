// SPDX-License-Identifier: GPL-3.0-or-later
//
// One test per row of the spec's state table (docs/design/mix-balance-window.md,
// section 4): the state, the exact status line, which controls are enabled
// and whether the refusal is held. The states are checked, not the pixels.
#include "mix_balance_test_support.h"

using namespace sonora::ui_mix_balance;
using namespace sonora::ui_mix_balance::test;
namespace ui_tone_match = sonora::ui_tone_match;

namespace {

ui_tone_match::ReferenceInfo ref(double length_s, bool ok = true) {
    ui_tone_match::ReferenceInfo r;
    r.path = "/refs/my reference.wav";
    r.name = "my reference.wav";
    r.ok = ok;
    r.length_s = length_s;
    return r;
}

int test_empty() {
    Config c = config();
    c.tracks.clear();
    MixBalanceModel m(c);
    const View v = m.view();
    CHECK(v.state == State::Empty);
    CHECK_EQ_STR(v.status, "No audio track feeds the mix bus. Route a track to the bus, or pick tracks.");
    CHECK(!v.enabled.analyse && v.enabled.cancel && v.enabled.help);
    return 0;
}

int test_ready_and_none_picked() {
    MixBalanceModel m(config());
    View v = m.view();
    CHECK(v.state == State::Ready);
    CHECK_EQ_STR(v.status, "Ready. Analysis runs offline; no network.");
    CHECK(v.enabled.analyse && v.enabled.scope && v.enabled.target);
    CHECK_EQ_STR(v.scope_count, "Tracks 3 of 3 selected");
    CHECK_EQ_STR(v.role_note, "Role model not installed, using rules.");
    CHECK_EQ_STR(v.region_text, "Region 0:00.0 to 3:42.0");
    m.select_all(false);
    v = m.view();
    CHECK(v.state == State::Empty && !v.enabled.analyse);
    CHECK_EQ_STR(v.status, "No track is picked. Pick at least one track to analyse.");
    return 0;
}

int test_reference_states() {
    MixBalanceModel m(config());
    m.set_reference_mode(true);
    View v = m.view();
    CHECK(v.state == State::NoReference && v.held && !v.enabled.analyse && v.enabled.choose_file);
    CHECK_EQ_STR(v.status, "Choose a reference file, or pick a genre.");
    m.load_reference(ref(100.0, false));
    v = m.view();
    CHECK(v.state == State::RefInvalid && v.held);
    CHECK_EQ_STR(v.status, "This file cannot be read as audio.");
    CHECK_EQ_STR(v.reference_name, "my reference.wav");  // the name is kept, verbatim
    m.load_reference(ref(4.9));
    v = m.view();
    CHECK(v.state == State::RefTooShort && v.held && !v.enabled.analyse && v.enabled.choose_file);
    CHECK_EQ_STR(v.status, "The file is shorter than 5 s.");
    m.load_reference(ref(100.0));
    CHECK(m.view().state == State::Ready);
    MixRequest r;
    CHECK(m.make_request(r) && r.reference_path == "/refs/my reference.wav");
    CHECK(!m.view().provisional_line);  // the reference is the data
    return 0;
}

int test_no_render_is_said_not_hidden() {
    MixBalanceModel m(config(false));
    const View v = m.view();
    CHECK(v.state == State::NoRender && v.held && !v.enabled.analyse);
    CHECK(v.status.find("not available here") != std::string::npos);
    MixRequest r;
    CHECK(!m.make_request(r));
    return 0;
}

int test_provisional_line() {
    MixBalanceModel m(config());
    View v = m.view();
    CHECK(v.provisional_line);
    CHECK_EQ_STR(v.provisional_text, "Provisional curve: not measured yet. Results compare with a flat tilt.");
    Config c = config();
    c.table_provisional = false;
    c.nc_table = true;
    v = MixBalanceModel(c).view();
    CHECK(!v.provisional_line && v.nc_tag);
    return 0;
}

int test_analysing_and_stop() {
    MixBalanceModel m(config());
    m.begin_run();
    View v = m.view();
    CHECK(v.state == State::Analysing && v.show_progress && v.enabled.stop);
    CHECK(!v.enabled.analyse && !v.enabled.apply && !v.enabled.cancel && !v.enabled.scope);
    CHECK_EQ_STR(v.progress_text, "Rendering tracks");
    m.on_rendered();
    RunProgress p;
    p.known = true;
    p.step = 7;
    m.on_progress(p);
    v = m.view();
    CHECK_EQ_STR(v.status, "Searching. The best proposal so far is shown; it may change.");
    CHECK_EQ_STR(v.progress_text, "Step 7");  // a count: the analyzer reports no cap, so no bar and no ETA
    m.set_selected("1", false);               // inputs do not change under a run
    CHECK(m.view().tracks[0].selected);
    return 0;
}

int test_balanced() {
    MixBalanceModel m(config());
    run_to(m, outcome(report()));
    const View v = m.view();
    CHECK(v.state == State::Balanced);
    CHECK_EQ_STR(v.status, "Balanced: every band and metric within tolerance.");
    CHECK(v.enabled.apply && v.enabled.cancel && !v.enabled.stop);
    CHECK(v.enabled.ab == false);  // no preview render path: off, and it says so
    CHECK(v.ab_note.find("no render path") != std::string::npos);
    CHECK_EQ_STR(v.resolved_note, "Auto: nearest is Rock");
    CHECK_EQ_STR(v.proposal_title, "PROPOSAL");
    return 0;
}

int test_ab_on_with_a_preview_path() {
    Config c = config();
    c.preview_available = true;
    MixBalanceModel m(c);
    run_to(m, outcome(report()));
    CHECK(m.view().enabled.ab);
    return 0;
}

int test_nothing_to_do() {
    MixBalanceModel m(config());
    run_to(m, outcome(report(false)));
    const View v = m.view();
    CHECK(v.state == State::Nothing);
    CHECK_EQ_STR(v.status, "Nothing to do: the mix is already within tolerance. No insert is proposed.");
    CHECK_EQ_STR(v.proposal_title, "PROPOSAL  none");
    CHECK(v.cards.empty() && !v.enabled.apply && !v.enabled.ab && v.enabled.analyse && v.enabled.cancel);
    CHECK_EQ_STR(v.ab_note, "No difference");
    return 0;
}

int test_partly_balanced() {
    analyze::MixBalanceReport r = report();
    r.proposal.residuals[2] = residual("band_dynamics", "bus", 4.5, 3.0);  // CLOSE
    r.proposal.residuals[3] = residual("crest", "bus", 5.0, 2.0);          // BEYOND
    MixBalanceModel m(config());
    run_to(m, outcome(r));
    const View v = m.view();
    CHECK(v.state == State::Partly);
    CHECK_EQ_STR(v.status, "Partly balanced: 2 items beyond tolerance. Residuals show what the limits cannot reach.");
    CHECK(v.enabled.apply);
    return 0;
}

int test_out_of_reach() {
    analyze::MixBalanceReport r = report();
    r.before.bus_spectrum.db = {0, 0, 9, 0, 0, 0, 0, 0};
    r.after.bus_spectrum.db = {0, 0, 5, 0, 0, 0, 0, 0};  // the bus EQ stopped at its 3 dB
    r.proposal.bus.steps[0].params[2].value = -3.0;
    r.proposal.residuals[0] = residual("band_balance", "bus", 3.9, 2.0);
    MixBalanceModel m(config());
    run_to(m, outcome(r));
    const View v = m.view();
    CHECK(v.state == State::LimitStop);
    CHECK(v.status.rfind("Out of reach: 150-400 Hz needs -7.9 dB; the bus EQ stops at 3 dB. Residual ", 0) == 0);
    CHECK(v.enabled.apply && v.enabled.ab == false);
    bool noted = false;
    for (const auto& b : v.bands)
        if (b.name == "150-400 Hz") noted = b.note.rfind("limit: Bus EQ 3 dB reached. Residual", 0) == 0;
    CHECK(noted);  // never "balanced" for a residual a limit stopped
    bool at_limit = false;
    for (const auto& l : v.limits) at_limit = at_limit || (l.name == "Bus EQ 3 dB" && l.at_limit);
    CHECK(at_limit);
    return 0;
}

int test_budget_reached() {
    analyze::MixBalanceReport r = report();
    r.stopped_at_budget = true;
    MixBalanceModel m(config());
    run_to(m, outcome(r));
    CHECK(m.state() == State::Budget);
    CHECK_EQ_STR(m.view().status, "Stopped at budget: 180 s. Best proposal so far; not converged.");
    CHECK(m.view().enabled.apply);
    return 0;
}

int test_loudness_not_held() {
    analyze::MixBalanceReport r = report();
    r.proposal.residuals[4] = residual("loudness", "bus", 0.8, 0.5);
    MixBalanceModel m(config());
    run_to(m, outcome(r));
    const View v = m.view();
    CHECK(v.state == State::LoudnessNotHeld && v.held && !v.enabled.apply && !v.enabled.ab);
    CHECK_EQ_STR(v.status, "Loudness moved by 0.8 LU and could not be held. Apply is off.");
    CHECK(v.enabled.analyse && v.enabled.cancel && v.enabled.scope);
    return 0;
}

int test_not_enough_slots_and_a_scope_that_fits() {
    Config c = config();
    c.strips = [](const std::string& key, StripSlots& s) {
        s.op_id = key == "bus" ? 0 : 2;
        s.name = key == "bus" ? "Master" : "Bass";
        s.free = key == "bus" ? std::vector<std::uint8_t>{} : std::vector<std::uint8_t>{0, 1};
        return true;
    };
    MixBalanceModel m(c);
    run_to(m, outcome(report()));
    View v = m.view();
    CHECK(v.state == State::NotEnoughSlots && v.held && !v.enabled.apply);
    CHECK_EQ_STR(v.status, "Needs 1 free insert slot on Bus; it has 0.");
    CHECK(v.cards[0].caution && !v.cards[1].caution);
    m.set_apply_scope(Scope::Tracks);  // Apply Tracks, when its strips fit
    v = m.view();
    CHECK(v.state == State::Balanced && v.enabled.apply);
    return 0;
}

int test_cancelled_interrupted_error() {
    MixBalanceModel m(config());
    run_to(m, failure(RunOutcome::Kind::Cancelled));
    View v = m.view();
    CHECK(v.state == State::Cancelled && v.cards.empty() && v.enabled.analyse && v.enabled.cancel);
    CHECK_EQ_STR(v.status, "Search stopped. No proposal kept.");
    run_to(m, failure(RunOutcome::Kind::Interrupted));
    v = m.view();
    CHECK(v.state == State::Interrupted && v.held);
    CHECK_EQ_STR(v.status, "Search interrupted: the analyzer stopped before it wrote a report. No proposal kept.");
    run_to(m, failure(RunOutcome::Kind::Failed, "mixbalance: a track is silent"));
    v = m.view();
    CHECK(v.state == State::Error && v.held && v.enabled.analyse);
    CHECK_EQ_STR(v.status, "Analysis failed: mixbalance: a track is silent");
    return 0;
}

int test_edited_is_clamped_and_marked() {
    MixBalanceModel m(config());
    run_to(m, outcome(report()));
    // The bus EQ stops at 3 dB: a 9 dB boost typed in is held at the limit.
    CHECK(m.edit_param("bus#0:bell2_gain", 9.0));
    CHECK(m.proposal().bus.steps[0].params[2].value == 3.0);
    // A track cut stops at 6 dB, a boost at 3 dB.
    CHECK(m.edit_param("2#0:bell1_gain", -20.0));
    CHECK(m.proposal().tracks[0].chain.steps[0].params[2].value == -6.0);
    const View v = m.view();
    CHECK(v.state == State::Edited);
    CHECK_EQ_STR(v.status, "Edited after the analysis: the residuals are from the search, not from your edit.");
    CHECK(v.enabled.apply && v.cards[0].steps[0].edited);
    CHECK(!m.edit_param("bus#4:bell2_gain", 1.0) && !m.edit_param("nope", 1.0));
    return 0;
}

int test_applied() {
    MixBalanceModel m(config());
    run_to(m, outcome(report()));
    m.mark_applied();
    const View v = m.view();
    CHECK(v.state == State::Applied);
    CHECK_EQ_STR(v.status, "Applied as one undo step. Undo restores the inserts of the strips.");
    CHECK(v.enabled.open_insert_panel && v.enabled.close && !v.enabled.apply && !v.enabled.analyse && !v.enabled.cancel);
    return 0;
}

int test_a_new_input_drops_the_result() {
    MixBalanceModel m(config());
    run_to(m, outcome(report()));
    CHECK(m.has_result());
    m.set_selected("3", false);  // a proposal for other tracks would lie
    CHECK(!m.has_result() && m.view().cards.empty() && m.state() == State::Ready);
    run_to(m, outcome(report()));
    m.set_genre("jazz");
    CHECK(!m.has_result());
    CHECK(!m.set_genre("rock and roll"));  // a word that is not a genre
    return 0;
}

int test_a_fresh_model_per_window_session() {
    MixBalanceModel m(config());
    m.toggle_leader("1");
    m.set_region(10.0, 40.0);
    run_to(m, outcome(report()));
    MixBalanceModel fresh(config());  // what open() builds
    CHECK(fresh.leader().empty() && !fresh.has_result());
    CHECK(fresh.view().region_end_s == 222.0);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_empty();
    failed += test_ready_and_none_picked();
    failed += test_reference_states();
    failed += test_no_render_is_said_not_hidden();
    failed += test_provisional_line();
    failed += test_analysing_and_stop();
    failed += test_balanced();
    failed += test_ab_on_with_a_preview_path();
    failed += test_nothing_to_do();
    failed += test_partly_balanced();
    failed += test_out_of_reach();
    failed += test_budget_reached();
    failed += test_loudness_not_held();
    failed += test_not_enough_slots_and_a_scope_that_fits();
    failed += test_cancelled_interrupted_error();
    failed += test_edited_is_clamped_and_marked();
    failed += test_applied();
    failed += test_a_new_input_drops_the_result();
    failed += test_a_fresh_model_per_window_session();
    return failed ? 1 : 0;
}
