// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The chord track as the interface edits it: text in, text out, one undo
// step per edit. Plain C++ (no Qt) so it tests without a display. Control
// thread only (ADR-0126).

#include <string>
#include <string_view>
#include <vector>

#include "sonora/midi/chord_follow.h"
#include "sonora/midi/chord_track.h"

namespace sonora::ui {

struct ChordRow {
    midi::Tick tick = 0;
    std::string text;
};

class ChordTrackModel {
public:
    // Each returns false and leaves the track untouched on bad text, a
    // missing chord, or a move onto nothing to move.
    bool add(midi::Tick tick, std::string_view text);
    bool move(midi::Tick from, midi::Tick to);
    bool remove(midi::Tick tick);
    bool rename(midi::Tick tick, std::string_view text);

    std::vector<ChordRow> rows() const;
    const midi::ChordTrack& track() const { return track_; }

    // Returns a new list; `notes` is never modified.
    midi::NoteList apply_follow(const midi::NoteList& notes, midi::FollowMode mode,
                                const midi::Chord& reference) const;

    bool can_undo() const { return !undo_.empty(); }
    bool undo();  // restores the previous track

private:
    void push_undo();  // chord_track_actions.cpp

    midi::ChordTrack track_;
    std::vector<midi::ChordTrack> undo_;
};

}  // namespace sonora::ui
