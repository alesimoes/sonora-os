// SPDX-License-Identifier: GPL-3.0-or-later
//
// The note edits: the key, Correct, the drag, every dial, added vibrato, split
// and join, a reopened edit list, and what a new session forgets.
#include "pitch_test_support.h"

using namespace sonora;
using namespace sonora::ui_pitch;
using namespace pitchtest;

namespace {

int test_open_changes_nothing() {
    PitchEditorModel m;
    CHECK(open_three(m));
    CHECK(m.size() == 3 && !m.edited() && m.spec().notes.empty() && m.target() == nullptr);
    CHECK(m.note(0).sung_cents == -1170.0);
    CHECK(m.key() == 0 && m.scale() == pitch::Scale::Major);
    CHECK(m.key_note() == "Heard in the take, 90 % sure");
    return 0;
}

int test_where_the_key_comes_from() {
    std::string why;
    PitchEditorModel unsure;
    CHECK(unsure.open(region(), analysis({{0, 24000, -900.0}}, 48000, 0.3), {}, why));
    CHECK(unsure.scale() == pitch::Scale::Chromatic);
    CHECK(unsure.key_note().find("Key not clear (30 %)") == 0);

    pitch::VoiceAnalysis a = three_notes();
    a.key.tonic = 9;
    a.key.minor = true;
    a.key.from_session = true;
    a.key.confidence = 1.0;
    PitchEditorModel session;
    CHECK(session.open(region(), a, {}, why));
    CHECK(session.key() == 9 && session.scale() == pitch::Scale::NaturalMinor);
    CHECK(session.key_note() == "From the session key");
    CHECK(session.set_key(2, why) && session.key_note() == "Chosen by you");
    CHECK(!session.set_key(12, why));
    return 0;
}

int test_correct_to_key_is_natural() {
    PitchEditorModel m;
    CHECK(open_three(m));
    std::string why;
    CHECK(m.correct_all(why));
    const api::TuneSpec spec = m.spec();
    CHECK(spec.notes.size() == 3);
    CHECK(spec.notes[0].target_cents == -1200 && spec.notes[1].target_cents == -900 &&
          spec.notes[2].target_cents == -500);
    for (const api::TuneNote& n : spec.notes) {
        CHECK(n.correction_pct == 100 && n.drift_pct == 50 && n.vibrato_pct == 100);
        CHECK(n.vibrato_depth_cents == 0 && n.transition_ms == 0);
    }
    CHECK(m.set_amount(60.0, why) && m.correct_all(why));
    CHECK(m.note(0).tune.correction_pct == 60);
    CHECK(std::fabs(sounding_cents(m.note(0)) - (-1188.0)) < 1e-9);
    CHECK(!m.set_amount(101.0, why));
    return 0;
}

int test_drag() {
    PitchEditorModel m;
    CHECK(open_three(m));
    std::string why;
    CHECK(m.begin_drag(1, why) && m.drag_to(0.0, why));
    CHECK(!m.edited());  // a click selects, it does not tune
    CHECK(m.drag_to(200.0, why));
    CHECK(m.note(1).tune.target_cents == -700 && m.note(1).tune.correction_pct == 100);
    m.set_snap_mode(SnapMode::Off);
    CHECK(m.drag_to(10.0, why) && m.note(1).tune.target_cents == -925);
    // Never further from what was sung than the render reaches.
    CHECK(m.drag_to(3000.0, why) && m.note(1).tune.target_cents == -235);
    CHECK(m.drag_to(-3000.0, why) && m.note(1).tune.target_cents == -1635);
    m.end_drag();
    CHECK(!m.drag_to(10.0, why));
    CHECK(m.select(2) && m.nudge(1, why) && m.note(2).tune.target_cents == -400);
    return 0;
}

int test_dials() {
    PitchEditorModel m;
    CHECK(open_three(m));
    std::string why;
    CHECK(!m.set_value(NoteField::Centre, 50, why) && why == "pitch: select a note first");
    CHECK(m.select(0));
    // Centre on a note nobody placed aims at the key in force.
    CHECK(m.set_value(NoteField::Centre, 100, why) && m.note(0).tune.target_cents == -1200);
    CHECK(m.set_key(1, why) && m.note(0).tune.target_cents == -1100);
    CHECK(m.set_value(NoteField::Drift, 30, why) && m.note(0).tune.drift_pct == 30);
    CHECK(m.set_value(NoteField::Vibrato, 500, why) && m.note(0).tune.vibrato_pct == 200);
    CHECK(m.set_value(NoteField::Transition, 120, why) && m.note(0).tune.transition_ms == 120);
    CHECK(m.set_value(NoteField::Formant, -900, why) && m.note(0).tune.formant_cents == -700);
    CHECK(m.set_value(NoteField::Gain, -3.5, why) && m.note(0).tune.gain_db == -3.5);
    CHECK(!m.set_value(NoteField::Gain, std::nan(""), why));
    NoteField f;
    CHECK(note_field("attack", f) && f == NoteField::Attack && !note_field("wow", f));
    return 0;
}

int test_added_vibrato() {
    PitchEditorModel m;
    CHECK(open_three(m));
    std::string why;
    CHECK(m.select(2));
    CHECK(!m.set_value(NoteField::Depth, 40, why) && why.find("Add vibrato") != std::string::npos);
    CHECK(!m.edited());
    CHECK(m.toggle_added_vibrato(why));
    const api::TuneNote& t = m.note(2).tune;
    CHECK(t.vibrato_rate_hz == 5.5 && t.vibrato_depth_cents == 30);
    CHECK(t.vibrato_delay_ms == 250 && t.vibrato_attack_ms == 300 && m.edited());
    CHECK(m.set_value(NoteField::Rate, 0.0, why) && t.vibrato_rate_hz == 0.5);
    CHECK(m.set_value(NoteField::Depth, 80, why) && m.set_value(NoteField::Delay, 100, why) &&
          m.set_value(NoteField::Attack, 9000, why));
    CHECK(t.vibrato_depth_cents == 80 && t.vibrato_delay_ms == 100 && t.vibrato_attack_ms == 5000);
    CHECK(api::validate_tune_spec(m.spec(), why));
    CHECK(m.toggle_added_vibrato(why) && !m.edited());
    return 0;
}

int test_split_and_join() {
    PitchEditorModel m;
    CHECK(open_three(m));
    std::string why;
    CHECK(m.select(0) && m.split(30000, why));
    CHECK(m.size() == 4 && m.note(0).tune.end == 30000 && m.note(1).tune.start == 30000 &&
          m.note(1).tune.end == 48000);
    CHECK(m.join_next(why));
    CHECK(m.size() == 3 && m.note(0).tune.start == 24000 && m.note(0).tune.end == 48000);
    // A point outside the note splits it in the middle.
    CHECK(m.split(0, why) && m.note(0).tune.end == 36000);
    // The note before a long silence has nothing to join.
    CHECK(m.select(2) && !m.join_next(why) && why.find("too far") != std::string::npos);
    CHECK(m.select(3) && !m.join_next(why));
    CHECK(m.correct_all(why) && m.reset_edits(why));
    CHECK(m.size() == 3 && !m.edited() && m.selected() == -1);
    return 0;
}

int test_reopened_edit_list() {
    api::TuneNote saved;
    saved.start = 48000;
    saved.end = 60000;
    saved.target_cents = -700;
    saved.vibrato_pct = 0;
    PitchEditorModel m;
    std::string why;
    CHECK(m.open(region(), three_notes(), {saved}, why));
    // The saved span as saved, the rest of that note and the others untouched.
    CHECK(m.size() == 4 && m.edited());
    CHECK(m.note(1).tune.start == 48000 && m.note(1).tune.end == 60000);
    CHECK(m.note(2).tune.start == 60000 && m.note(2).tune.end == 72000);
    const api::TuneSpec spec = m.spec();
    CHECK(spec.notes.size() == 1 && api::format_tune_param(spec) ==
                                        "n=48000:60000:-700:100:50:0:0");
    saved.end = 200000;
    CHECK(!m.open(region(), three_notes(), {saved}, why) && !m.is_open() && !m.notice().empty());
    return 0;
}

int test_refusals_and_reset() {
    PitchEditorModel m;
    std::string why;
    CHECK(!m.open(region(), pitch::VoiceAnalysis{}, {}, why));
    CHECK(m.notice() == why && why.find("no sung notes") != std::string::npos);
    CHECK(!m.correct_all(why));

    CHECK(open_three(m) && m.notice().empty());
    CHECK(m.set_amount(20, why) && m.select(1) && m.correct_all(why));
    m.set_snap_mode(SnapMode::Off);
    m.reset_session();
    CHECK(!m.is_open() && m.size() == 0 && m.selected() == -1 && m.amount() == 100.0);
    CHECK(m.snap_mode() == SnapMode::Scale && m.key_note().empty() && m.status().empty());
    m.analysing(region());
    CHECK(!m.is_open() && m.status() == "Listening to Lead 1...");
    m.fail("not one voice");
    CHECK(m.notice() == "not one voice" && m.status().empty());
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_open_changes_nothing();
    failed += test_where_the_key_comes_from();
    failed += test_correct_to_key_is_natural();
    failed += test_drag();
    failed += test_dials();
    failed += test_added_vibrato();
    failed += test_split_and_join();
    failed += test_reopened_edit_list();
    failed += test_refusals_and_reset();
    if (failed == 0) std::printf("ui_pitch_model: ok\n");
    return failed == 0 ? 0 : 1;
}
