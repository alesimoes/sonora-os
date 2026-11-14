// SPDX-License-Identifier: GPL-3.0-or-later
// Accept cases of the chord track model (ADR-0126): every edit that should
// succeed succeeds, lands where the operator asked and is recorded as one
// undo step. Reject cases live in test_chord_track_model.cpp.
#include "../../../common/midi/tests/check.h"

#include <cstdint>
#include <string>

#include "chord_track_model.h"
#include "sonora/midi/chord.h"

using namespace sonora;
using namespace sonora::ui;

namespace {

std::string text_of(const char* chord) {
    return midi::format_chord(*midi::parse_chord(chord));
}

midi::NoteList one_note(midi::Tick start, std::uint8_t pitch) {
    midi::Note n;
    n.start = start;
    n.length = 240;
    n.pitch = pitch;
    n.velocity = 90;
    return midi::NoteList{n};
}

}  // namespace

// add() on an empty track records the chord at the requested tick.
static int add_accepts_on_empty_track() {
    ChordTrackModel m;
    CHECK(m.add(0, "C"));
    CHECK(m.rows().size() == 1);
    CHECK(m.rows()[0].tick == 0);
    CHECK(m.rows()[0].text == text_of("C"));
    return 0;
}

// add() at a new tick keeps the rows sorted by tick, not by insertion order.
static int add_keeps_rows_sorted() {
    ChordTrackModel m;
    CHECK(m.add(480, "G"));
    CHECK(m.add(0, "C"));
    CHECK(m.add(960, "Am"));
    CHECK(m.rows().size() == 3);
    CHECK(m.rows()[0].tick == 0);
    CHECK(m.rows()[1].tick == 480);
    CHECK(m.rows()[2].tick == 960);
    CHECK(m.rows()[2].text == text_of("Am"));
    return 0;
}

// add() on an occupied tick replaces the chord; the track stays one-per-tick.
static int add_replaces_at_same_tick() {
    ChordTrackModel m;
    CHECK(m.add(0, "C"));
    CHECK(m.add(0, "G"));
    CHECK(m.rows().size() == 1);
    CHECK(m.rows()[0].text == text_of("G"));
    return 0;
}

// rename() on an existing tick swaps the text and keeps the tick.
static int rename_accepts_existing_tick() {
    ChordTrackModel m;
    CHECK(m.add(480, "C"));
    CHECK(m.rename(480, "Am"));
    CHECK(m.rows().size() == 1);
    CHECK(m.rows()[0].tick == 480);
    CHECK(m.rows()[0].text == text_of("Am"));
    return 0;
}

// move() relocates an existing chord and removes it from its old tick.
static int move_accepts_existing_chord() {
    ChordTrackModel m;
    CHECK(m.add(0, "C"));
    CHECK(m.move(0, 96));
    CHECK(m.rows().size() == 1);
    CHECK(m.rows()[0].tick == 96);
    CHECK(m.rows()[0].text == text_of("C"));
    return 0;
}

// move() onto its own tick is an accepted no-op: true, and nothing moves.
static int move_to_same_tick_accepts_noop() {
    ChordTrackModel m;
    CHECK(m.add(0, "C"));
    CHECK(m.move(0, 0));
    CHECK(m.rows().size() == 1);
    CHECK(m.rows()[0].tick == 0);
    return 0;
}

// remove() on an existing tick empties that slot and reports success.
static int remove_accepts_existing_tick() {
    ChordTrackModel m;
    CHECK(m.add(0, "C"));
    CHECK(m.add(480, "G"));
    CHECK(m.remove(0));
    CHECK(m.rows().size() == 1);
    CHECK(m.rows()[0].tick == 480);
    return 0;
}

// Each accepted edit is one undo step: undo() walks them back in order.
static int undo_walks_back_each_edit() {
    ChordTrackModel m;
    CHECK(m.add(0, "C"));
    CHECK(m.add(480, "G"));
    CHECK(m.undo());
    CHECK(m.rows().size() == 1);
    CHECK(m.rows()[0].tick == 0);
    CHECK(m.can_undo());
    CHECK(m.undo());
    CHECK(m.rows().empty());
    CHECK(!m.can_undo());
    return 0;
}

// A move that was accepted is undone back to the original tick.
static int undo_restores_moved_chord() {
    ChordTrackModel m;
    CHECK(m.add(0, "C"));
    CHECK(m.move(0, 96));
    CHECK(m.undo());
    CHECK(m.rows().size() == 1);
    CHECK(m.rows()[0].tick == 0);
    return 0;
}

// apply_follow() on an accepted track returns one note per input note and
// never edits the input list.
static int apply_follow_accepts_and_leaves_input() {
    ChordTrackModel m;
    CHECK(m.add(0, "C"));
    const midi::NoteList notes = one_note(0, 61);
    const auto ref = *midi::parse_chord("C");
    const auto out = m.apply_follow(notes, midi::FollowMode::Transpose, ref);
    CHECK(out.size() == notes.size());
    CHECK(notes.size() == 1 && notes[0].pitch == 61 && notes[0].start == 0);
    return 0;
}

int main() {
    RUN(add_accepts_on_empty_track);
    RUN(add_keeps_rows_sorted);
    RUN(add_replaces_at_same_tick);
    RUN(rename_accepts_existing_tick);
    RUN(move_accepts_existing_chord);
    RUN(move_to_same_tick_accepts_noop);
    RUN(remove_accepts_existing_tick);
    RUN(undo_walks_back_each_edit);
    RUN(undo_restores_moved_chord);
    RUN(apply_follow_accepts_and_leaves_input);
    return 0;
}
