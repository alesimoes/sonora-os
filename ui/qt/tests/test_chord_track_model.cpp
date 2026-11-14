// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../../common/midi/tests/check.h"
#include "chord_track_model.h"

using namespace sonora;
using namespace sonora::ui;

static int one_per_tick() {
    ChordTrackModel m;
    CHECK(m.add(0, "C"));
    CHECK(m.add(0, "Am"));
    CHECK(m.rows().size() == 1 && m.rows()[0].text == "Am");
    return 0;
}
static int bad_text() {
    ChordTrackModel m;
    m.add(0, "C");
    CHECK(!m.add(10, "zzz"));
    CHECK(!m.rename(0, "zzz"));
    CHECK(m.rows().size() == 1 && m.rows()[0].text == "C");
    return 0;
}
static int follow_matches() {
    ChordTrackModel m;
    m.add(0, "C");
    m.add(480, "G");
    midi::NoteList notes;
    midi::ChordTrack ref;
    ref.set(0, *midi::parse_chord("C"));
    ref.set(480, *midi::parse_chord("G"));
    const auto c = *midi::parse_chord("C");
    for (auto mode : {midi::FollowMode::Transpose, midi::FollowMode::SnapToChord}) {
        auto got = m.apply_follow(notes, mode, c);
        auto want = midi::follow_chords(notes, ref, c, mode);
        CHECK(got.size() == want.size());
    }
    return 0;
}
static int undo_restores() {
    ChordTrackModel m;
    m.add(0, "C");
    m.move(0, 96);
    CHECK(m.rows()[0].tick == 96);
    CHECK(m.undo());
    CHECK(m.rows()[0].tick == 0);
    m.remove(0);
    CHECK(m.rows().empty());
    CHECK(m.undo() && m.rows().size() == 1);
    return 0;
}
int main() {
    RUN(one_per_tick);
    RUN(bad_text);
    RUN(follow_matches);
    RUN(undo_restores);
    return 0;
}
