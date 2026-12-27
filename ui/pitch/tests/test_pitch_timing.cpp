// SPDX-License-Identifier: GPL-3.0-or-later
//
// Notes in time (ADR-0398): the drag and what it does to the neighbours, the
// proposals and refusing one, how much of a move is kept, and what is sent.
#include <cmath>
#include <cstdlib>
#include <string>

#include "pitch_test_support.h"
#include "sonora/ui_pitch/pitch_view.h"

using namespace sonora;
using namespace sonora::ui_pitch;
using namespace pitchtest;

namespace {

int32_t starts(const PitchEditorModel& m, std::size_t i) { return m.note(i).tune.move_start; }
int32_t ends(const PitchEditorModel& m, std::size_t i) { return m.note(i).tune.move_end; }

// Notes at 24000-48000, 48000-72000 (touching) and 96000-120000 of 144000.
int test_drag_sideways() {
    PitchEditorModel m;
    std::string why;
    CHECK(open_three(m));
    CHECK(!m.drag_time_to(100, NotePart::Body, why));  // nothing pressed
    CHECK(m.begin_drag(2, why) && m.drag_time_to(4800, NotePart::Body, why));
    CHECK(m.drag_time_to(2400, NotePart::Body, why));  // from where it began, not added up
    m.end_drag();
    CHECK(starts(m, 2) == 2400 && ends(m, 2) == 2400 && m.edited());
    CHECK(!api::tune_moved(m.note(0).tune) && !api::tune_moved(m.note(1).tune));
    CHECK(m.undo_edit(why) && !m.edited() && !m.can_undo_edit());

    // The note it touches gives way: no hole opens between them.
    CHECK(m.begin_drag(1, why) && m.drag_time_to(2400, NotePart::Body, why));
    m.end_drag();
    CHECK(starts(m, 0) == 0 && ends(m, 0) == 2400 && starts(m, 1) == 2400 && ends(m, 1) == 2400);
    CHECK(m.undo_edit(why));

    // An edge changes the length alone.
    CHECK(m.begin_drag(2, why) && m.drag_time_to(-4800, NotePart::Start, why));
    m.end_drag();
    CHECK(starts(m, 2) == -4800 && ends(m, 2) == 0);
    return 0;
}

int test_a_drag_stops_at_the_neighbours() {
    PitchEditorModel m;
    std::string why;
    CHECK(open_three(m));
    CHECK(m.begin_drag(2, why) && m.drag_time_to(-90000, NotePart::Body, why));
    m.end_drag();
    // 10 ms of the gap is left.
    CHECK(std::abs(starts(m, 2) + 24000 - 480) <= 1);
    CHECK(m.status().find("As far as") == 0);
    CHECK(api::validate_tune_spec(m.spec(), why) && api::tune_notes_fit(m.spec(), 144000, why));
    // And at the region's end.
    CHECK(m.undo_edit(why) && m.begin_drag(2, why) && m.drag_time_to(90000, NotePart::Body, why));
    m.end_drag();
    CHECK(std::abs(ends(m, 2) - 24000) <= 1);
    // A note is not squeezed out of existence.
    CHECK(m.undo_edit(why) && m.begin_drag(0, why) && m.drag_time_to(40000, NotePart::Start, why));
    m.end_drag();
    CHECK(std::abs(starts(m, 0) - 16000) <= 1);
    return 0;
}

int test_the_neighbours_are_sent_too() {
    PitchEditorModel m;
    std::string why;
    CHECK(open_three(m));
    CHECK(m.begin_drag(2, why) && m.drag_time_to(2400, NotePart::Body, why));
    m.end_drag();
    const api::TuneSpec spec = m.spec();
    // Note 1 is unedited but holds its place; note 0 has nothing to do with it.
    CHECK(spec.notes.size() == 2 && spec.notes[0].start == 48000 && !changes_sound(spec.notes[0]));
    CHECK(m.time_map().heard_at(96000.0) == 98400.0 && m.time_map().heard_at(72000.0) == 72000.0);
    return 0;
}

int test_proposals_wait_to_be_accepted() {
    PitchEditorModel m;
    std::string why;
    CHECK(open_three(m));
    // Beats at 23000, 50000, 96100 and 130000.
    const std::vector<uint64_t> beats{23000, 50000, 96100, 130000};
    CHECK(m.propose_timing(beats, 150.0, "the grid", why));
    CHECK(!m.edited());  // shown, not done
    // The third is 2 ms off: on it already.
    CHECK(m.proposals().size() == 2 && m.proposals()[0].shift == -1000 && m.proposals()[1].shift == 2000);
    CHECK(m.toggle_proposal(0) && m.accepted_proposals() == 1 && !m.toggle_proposal(2));
    CHECK(m.accept_timing(why) && m.proposals().empty());
    CHECK(starts(m, 0) == 0 && ends(m, 0) == 2000 && starts(m, 1) == 2000);
    CHECK(m.undo_edit(why) && !m.edited());

    // Everything refused: nothing to accept, and it says so.
    CHECK(m.propose_timing(beats, 150.0, "the grid", why));
    CHECK(m.toggle_proposal(0) && m.toggle_proposal(1) && !m.accept_timing(why) && !m.edited());
    // An edit makes the offer stale.
    CHECK(m.set_value(NoteField::Gain, -1, why) && m.proposals().empty());
    CHECK(!m.propose_timing({}, 150.0, "Drums", why) && why.find("Drums") != std::string::npos);
    return 0;
}

int test_far_notes_and_shared_places() {
    PitchEditorModel m;
    std::string why;
    CHECK(open_three(m));
    CHECK(m.propose_timing({60000}, 100.0, "the grid", why) && m.proposals().empty());
    CHECK(m.status().find("too far") != std::string::npos);
    // Notes 0 and 1 are both near 40000; the nearer one gets it.
    CHECK(m.propose_timing({40000}, 1000.0, "the grid", why));
    CHECK(m.proposals().size() == 1 && m.proposals()[0].note == 1);
    // Only the selection is offered a place.
    CHECK(m.select(2) && m.propose_timing({23000, 97000}, 150.0, "the grid", why));
    CHECK(m.proposals().size() == 1 && m.proposals()[0].note == 2);
    return 0;
}

int test_how_much_of_the_move() {
    PitchEditorModel m;
    std::string why;
    CHECK(open_three(m));
    CHECK(!m.set_timing(50, why) && why.find("Align") != std::string::npos);
    CHECK(m.propose_timing({98000}, 150.0, "the grid", why) && m.set_timing_amount(50, why));
    CHECK(m.accept_timing(why));
    CHECK(starts(m, 2) == 1000 && ends(m, 2) == 1000 && m.note(2).timing_pct == 50);
    // The dial goes on from there, to the whole move and back to as sung.
    CHECK(m.set_timing(100, why) && starts(m, 2) == 2000);
    CHECK(m.set_timing(0, why) && starts(m, 2) == 0 && !m.edited());
    CHECK(m.set_timing(80, why) && starts(m, 2) == 1600 && m.was_moved(2));
    CHECK(!m.set_timing(101, why) && !m.set_timing_amount(-1, why));
    return 0;
}

int test_split_and_join_keep_the_time() {
    PitchEditorModel m;
    std::string why;
    CHECK(open_three(m));
    CHECK(m.begin_drag(2, why) && m.drag_time_to(2400, NotePart::End, why));
    m.end_drag();
    CHECK(m.split(108000, why) && m.size() == 4);
    CHECK(ends(m, 2) == 1200 && starts(m, 3) == 1200 && ends(m, 3) == 2400);
    CHECK(api::validate_tune_spec(m.spec(), why));
    CHECK(m.join_next(why) && starts(m, 2) == 0 && ends(m, 2) == 2400);
    return 0;
}

int test_an_engine_without_it() {
    PitchEditorModel m;
    std::string why;
    m.set_capability(pitch_capability({kSampleEditCommand}, {api::kCapabilityPitchTune}));
    CHECK(m.capability().available && !m.capability().timing);
    CHECK(open_three(m) && m.begin_drag(2, why));
    CHECK(!m.drag_time_to(2400, NotePart::Body, why) && why.find("pitch.tune.time") != std::string::npos);
    CHECK(!m.propose_timing({97000}, 150.0, "the grid", why) && !m.edited());
    return 0;
}

int test_drawn_where_it_is_heard() {
    PitchEditorModel m;
    std::string why;
    CHECK(open_three(m));
    TimeWindow t;
    t.reset(144000, kRate);
    const PitchViewport v = fit_viewport(m, 1440.0, 360.0, t);  // 100 frames a pixel
    CHECK(m.propose_timing({98000}, 150.0, "the grid", why));
    const std::vector<ProposalMark> marks = proposal_marks(m, v);
    CHECK(marks.size() == 1 && marks[0].note == 2 && std::fabs(marks[0].x - 980.0) < 1e-6);
    CHECK(marks[0].label == "+42 ms" && marks[0].accepted);
    CHECK(m.accept_timing(why));
    const std::vector<NoteBlob> blobs = note_blobs(m, v);
    CHECK(std::fabs(blobs[2].x - 980.0) < 1e-6 && std::fabs(blobs[2].origin_x - 960.0) < 1e-6);
    CHECK(blobs[2].moved && !blobs[1].moved);
    CHECK(part_at(blobs[2], blobs[2].x + 1) == NotePart::Start);
    CHECK(part_at(blobs[2], blobs[2].x + blobs[2].w - 1) == NotePart::End);
    CHECK(part_at(blobs[2], blobs[2].x + 100) == NotePart::Body);
    // The curve goes with its note.
    const Curves sung = sung_curves(m, v);
    CHECK(sung.size() == 2 && std::fabs(sung[1][0] - 980.0) < 1e-6);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_drag_sideways();
    failed += test_a_drag_stops_at_the_neighbours();
    failed += test_the_neighbours_are_sent_too();
    failed += test_proposals_wait_to_be_accepted();
    failed += test_far_notes_and_shared_places();
    failed += test_how_much_of_the_move();
    failed += test_split_and_join_keep_the_time();
    failed += test_an_engine_without_it();
    failed += test_drawn_where_it_is_heard();
    if (failed == 0) std::printf("ui_pitch_timing: ok\n");
    return failed == 0 ? 0 : 1;
}
