// SPDX-License-Identifier: GPL-3.0-or-later
//
// Several notes at once: selecting them, one dial or pitch move for all of
// them as one undo step, mixed values, and what Vibrato does to the curve.
#include <algorithm>

#include "pitch_test_support.h"
#include "sonora/ui_pitch/pitch_view.h"

using namespace sonora;
using namespace sonora::ui_pitch;
using namespace pitchtest;

namespace {

int test_selecting() {
    PitchEditorModel m;
    std::string why;
    CHECK(!m.select_all(why) && !why.empty());
    CHECK(open_three(m));
    CHECK(m.select_all(why) && m.selection().size() == 3);
    CHECK(m.select(1) && m.selection().size() == 1);
    CHECK(m.toggle_selected(0) && m.selection().size() == 2 && m.selected() == 0);
    CHECK(m.toggle_selected(0) && m.selection().size() == 1 && m.selected() == 1);
    CHECK(m.select(0) && m.extend_selection(2) && m.selection().size() == 3 && m.selected() == 0);
    CHECK(!m.toggle_selected(3) && !m.extend_selection(-1));

    TimeWindow time;
    time.reset(144000, kRate);
    const PitchViewport v = fit_viewport(m, 780, 450, time);
    const std::vector<NoteBlob> blobs = note_blobs(m, v);
    CHECK(blobs_in_box(blobs, 0, 0, 780, 450).size() == 3);
    // Dragged right to left, over the first two only.
    CHECK(blobs_in_box(blobs, blobs[1].x + 1, 450, 0, 0) == (std::vector<int>{0, 1}));
    NoteSelection base;
    base.only(2);
    m.select_many({0}, base);
    CHECK(m.is_selected(0) && !m.is_selected(1) && m.is_selected(2));
    return 0;
}

int test_dials_reach_every_note_in_one_step() {
    PitchEditorModel m;
    CHECK(open_three(m));
    std::string why;
    CHECK(m.select(1) && m.set_value(NoteField::Drift, 40, why));
    CHECK(m.select_all(why));
    CHECK(m.mixed(NoteField::Drift) && !m.mixed(NoteField::Gain));
    // Looking at a mixed dial changes nothing.
    CHECK(m.note(0).tune.drift_pct == 100 && m.note(1).tune.drift_pct == 40);

    const struct {
        NoteField field;
        double value;
    } dials[] = {{NoteField::Centre, 80},  {NoteField::Drift, 20},   {NoteField::Vibrato, 0},
                 {NoteField::Transition, 90}, {NoteField::Formant, 100}, {NoteField::Gain, -2}};
    for (const auto& d : dials) {
        CHECK(m.set_value(d.field, d.value, why));
        for (std::size_t i = 0; i < m.size(); ++i) {
            CHECK(field_value(m.note(i).tune, d.field) == d.value);
        }
        CHECK(!m.mixed(d.field));
    }
    // A turn of a dial is one step, however many positions it passed.
    m.begin_gesture();
    CHECK(m.set_value(NoteField::Gain, -3, why) && m.set_value(NoteField::Gain, -6, why));
    m.end_gesture();
    CHECK(m.undo_edit(why));
    for (std::size_t i = 0; i < m.size(); ++i) CHECK(m.note(i).tune.gain_db == -2);
    CHECK(m.selection().size() == 3);
    return 0;
}

int test_added_vibrato_on_several() {
    PitchEditorModel m;
    CHECK(open_three(m));
    std::string why;
    CHECK(m.select(0) && m.toggle_added_vibrato(why) && m.set_value(NoteField::Depth, 60, why));
    CHECK(m.select_all(why) && m.with_added_vibrato() == 1);
    // Depth reaches the others too: it gives them a vibrato.
    CHECK(m.set_value(NoteField::Depth, 90, why) && m.with_added_vibrato() == 3);
    for (std::size_t i = 0; i < m.size(); ++i) CHECK(m.note(i).tune.vibrato_depth_cents == 90);
    CHECK(m.undo_edit(why) && m.with_added_vibrato() == 1);
    // On for the rest; the one that had it keeps its own settings.
    CHECK(m.toggle_added_vibrato(why) && m.with_added_vibrato() == 3);
    CHECK(m.note(0).tune.vibrato_depth_cents == 60 && m.note(1).tune.vibrato_depth_cents == 30);
    CHECK(m.mixed(NoteField::Depth) && !m.mixed(NoteField::Rate));
    const struct {
        NoteField field;
        double value;
    } dials[] = {{NoteField::Rate, 6}, {NoteField::Depth, 45}, {NoteField::Delay, 80},
                 {NoteField::Attack, 120}};
    for (const auto& d : dials) {
        CHECK(m.set_value(d.field, d.value, why));
        for (std::size_t i = 0; i < m.size(); ++i) {
            CHECK(field_value(m.note(i).tune, d.field) == d.value);
        }
    }
    CHECK(m.toggle_added_vibrato(why) && m.with_added_vibrato() == 0 && !m.edited());
    return 0;
}

int test_pitch_moves_keep_the_intervals() {
    PitchEditorModel m;
    CHECK(open_three(m));
    std::string why;
    CHECK(m.select_all(why) && m.nudge(1, why));
    CHECK(m.note(0).tune.target_cents == -1070 && m.note(1).tune.target_cents == -835 &&
          m.note(2).tune.target_cents == -400);
    CHECK(m.undo_edit(why) && !m.edited());

    // The grabbed note snaps to the scale; the others follow by the same amount.
    CHECK(m.begin_drag(2, why) && m.selection().size() == 3);
    CHECK(m.drag_to(100.0, why) && m.drag_to(300.0, why));  // E4 up to G4
    m.end_drag();
    CHECK(m.note(2).tune.target_cents == -200);
    CHECK(m.note(0).tune.target_cents == -870 && m.note(1).tune.target_cents == -635);
    CHECK(m.undo_edit(why) && !m.edited() && !m.can_undo_edit());

    // No further than the render reaches, for all alike.
    m.set_snap_mode(SnapMode::Off);
    CHECK(m.begin_drag(0, why) && m.drag_to(3000.0, why));
    m.end_drag();
    CHECK(m.note(0).tune.target_cents == -470 && m.note(1).tune.target_cents == -235 &&
          m.note(2).tune.target_cents == 200);
    // One that cannot take another semitone stops all of them.
    CHECK(!m.nudge(1, why) && m.note(1).tune.target_cents == -235);

    // Split and join are one note's.
    CHECK(!m.split(0, why) && !m.join_next(why) && m.size() == 3);
    return 0;
}

int test_history_ends_with_apply_and_session() {
    PitchEditorModel m;
    CHECK(open_three(m));
    std::string why;
    CHECK(m.select(0));
    CHECK(!m.can_undo_edit() && !m.undo_edit(why));
    CHECK(m.set_value(NoteField::Gain, 0, why) && !m.can_undo_edit());  // no change, no step
    CHECK(m.correct_all(why) && m.reset_edits(why));
    CHECK(m.undo_edit(why) && m.edited());
    CHECK(m.undo_edit(why) && !m.edited());
    CHECK(m.selected() == 0);  // undo brings the selection back with the notes
    CHECK(m.set_value(NoteField::Gain, -1, why) && m.can_undo_edit());
    CHECK(open_three(m) && !m.can_undo_edit() && m.selection().size() == 0);
    return 0;
}

int test_redo() {
    PitchEditorModel m;
    CHECK(open_three(m));
    std::string why;
    CHECK(!m.can_redo_edit() && !m.redo_edit(why) && !why.empty());
    CHECK(m.select(0) && m.set_value(NoteField::Gain, -2, why));
    CHECK(m.undo_edit(why) && m.can_redo_edit() && m.note(0).tune.gain_db == 0);
    CHECK(m.redo_edit(why) && !m.can_redo_edit() && m.note(0).tune.gain_db == -2);
    CHECK(m.can_undo_edit() && m.undo_edit(why));
    // Another edit replaces what could have been redone.
    CHECK(m.set_value(NoteField::Gain, -4, why) && !m.can_redo_edit());
    CHECK(m.undo_edit(why) && open_three(m) && !m.can_redo_edit());
    return 0;
}

// A box's base taken before an Undo of a split names a note that is gone.
int test_a_stale_box_base_is_dropped() {
    PitchEditorModel m;
    CHECK(open_three(m));
    std::string why;
    CHECK(m.select(2) && m.split(0, why) && m.size() == 4);
    CHECK(m.select(3));
    const NoteSelection base = m.selection();
    CHECK(m.undo_edit(why) && m.size() == 3);
    m.select_many({0}, base);
    CHECK(m.selection().size() == 1 && m.selected() == 0);
    return 0;
}

// A note sung 40 cents either side of its centre at 5 Hz.
pitch::VoiceAnalysis with_vibrato() {
    pitch::VoiceAnalysis a = analysis({{24000, 72000, -900.0}}, 96000);
    for (std::size_t i = 0; i < a.contour.frames.size(); ++i) {
        if (!a.contour.frames[i].voiced) continue;
        a.contour.frames[i].cents +=
            float(40.0 * std::sin(2.0 * 3.14159265358979 * 5.0 * double(i * kHop) / kRate));
    }
    return a;
}

double swing(const pitch::TargetContour& t) {
    double most = 0.0;
    for (std::size_t i = 0; i < t.target_cents.size(); ++i) {
        if (t.voiced[i]) most = std::max(most, std::fabs(t.target_cents[i] + 900.0));
    }
    return most;
}

// Through the real target_contour: Vibrato scales what was sung, with no added
// vibrato at all.
int test_vibrato_scales_the_sung_one() {
    PitchEditorModel m;
    std::string why;
    CHECK(m.open(region(), with_vibrato(), {}, why) && m.select_all(why));
    CHECK(m.set_value(NoteField::Vibrato, 0, why));
    CHECK(m.target() != nullptr && swing(*m.target()) < 1.0);
    CHECK(m.set_value(NoteField::Vibrato, 200, why));
    CHECK(m.target() != nullptr && swing(*m.target()) > 70.0);
    CHECK(m.with_added_vibrato() == 0);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_selecting();
    failed += test_dials_reach_every_note_in_one_step();
    failed += test_added_vibrato_on_several();
    failed += test_pitch_moves_keep_the_intervals();
    failed += test_history_ends_with_apply_and_session();
    failed += test_vibrato_scales_the_sung_one();
    failed += test_redo();
    failed += test_a_stale_box_base_is_dropped();
    if (failed == 0) std::printf("ui_pitch_selection: ok\n");
    return failed == 0 ? 0 : 1;
}
