// SPDX-License-Identifier: GPL-3.0-or-later
//
// A MIDI track has no audio playlist: a clipboard or range edit that reaches
// one refuses it or leaves it alone, and never reads what is not there.
// One case a run (argv[1]), so a crash names the path it is on.
#include <cstring>

#include "multi_clip_rig.h"

namespace {

// A MIDI track below the audio ones: row 4.
bool add_midi(Rig& r) {
    AddTrack op;
    op.track = r.doc.reserve_id();
    op.name = "Keys";
    op.channels = 0;
    op.playlist = r.doc.reserve_id();
    op.playlist_name = "Keys";
    op.kind = TrackKind::Midi;
    return r.doc.submit(op, r.why);
}

int paste_onto() {
    Rig r;
    CHECK(add_midi(r));
    const std::size_t depth = r.depth();
    for (const bool picks : {false, true}) {
        CHECK(r.click(kIn10, 0));
        if (picks) CHECK(r.click(kIn20, 1, false, true));
        CHECK(r.c.copy(r.why));
        r.c.select_track(4);
        r.c.set_insertion(kBar);
        CHECK(!r.c.paste(r.why));
        CHECK(r.why.find("0-channel") != std::string::npos && r.depth() == depth);
    }
    return 0;
}

// A clipboard lane with nothing in it may land on the MIDI track.
int paste_a_gap() {
    for (const bool picks : {false, true}) {
        Rig r;
        CHECK(add_midi(r));
        if (picks) {
            CHECK(r.click(kIn10, 0) && r.click(2 * kBar + 3 * kBar / 8, 2, false, true));
        } else {
            r.c.select_range(0, 3 * kBar, 4 * kBar, 2);
        }
        CHECK(r.c.copy(r.why));
        r.c.select_track(3);
        r.c.set_insertion(8 * kBar);
        CHECK(r.c.paste(r.why));
        CHECK(r.at(3, picks ? 10 : 11, 8 * kBar));
    }
    return 0;
}

int ranges() {
    Rig r;
    CHECK(add_midi(r));
    const std::size_t depth = r.depth();
    const auto over_all = [&r]() { r.c.select_range(0, kBar, 6 * kBar, 5); };
    const auto left_alone = [&r]() {
        return r.c.take_follow_notice().find("Keys is a MIDI track") != std::string::npos;
    };
    over_all();
    CHECK(r.c.clear(r.why) && left_alone() && r.on(0).empty());
    CHECK(r.c.undo(r.why));
    over_all();
    CHECK(r.c.cut(r.why) && left_alone() && r.on(0).empty());
    CHECK(r.c.undo(r.why));
    over_all();
    CHECK(r.c.duplicate(r.why) && left_alone() && r.on(0).size() == 4);
    CHECK(r.c.undo(r.why));
    over_all();
    CHECK(r.c.repeat(2, r.why) && left_alone() && r.on(0).size() == 6);
    CHECK(r.c.undo(r.why));
    over_all();
    CHECK(r.c.delete_time(r.why) && left_alone());
    CHECK(r.c.undo(r.why));
    over_all();
    CHECK(r.c.insert_time(r.why) && left_alone());
    CHECK(r.c.undo(r.why) && r.depth() == depth);
    return 0;
}

int midi_only() {
    Rig r;
    CHECK(add_midi(r));
    const std::size_t depth = r.depth();
    r.c.select_range(4, kBar, 2 * kBar);
    CHECK(!r.c.clear(r.why));
    CHECK(!r.c.cut(r.why));
    CHECK(!r.c.duplicate(r.why));
    CHECK(!r.c.fade_selection(r.why) && r.why.find("MIDI") != std::string::npos);
    CHECK(r.depth() == depth);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    const char* which = argc > 1 ? argv[1] : "";
    if (std::strcmp(which, "paste") == 0) return paste_onto();
    if (std::strcmp(which, "gap") == 0) return paste_a_gap();
    if (std::strcmp(which, "ranges") == 0) return ranges();
    if (std::strcmp(which, "only") == 0) return midi_only();
    std::fprintf(stderr, "usage: %s paste|gap|ranges|only\n", argv[0]);
    return 2;
}
