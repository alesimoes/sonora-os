// SPDX-License-Identifier: GPL-3.0-or-later
//
// The note map of AS Root (ADR-0413 section 1): the fundamentals a guitar plays
// over the session's timeline, and what the user does to them. Notes are in
// order and never overlap, whatever the edit: the plug-in raises one at a time.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "sonora/pitch/root_line.h"

namespace sonora::ui_root_notes {

// What the plug-in takes as a note (plugins/native/root, root.h).
inline constexpr double kLowestHz = 30.0;
inline constexpr double kHighestHz = 500.0;

struct MapNote {
    std::int64_t start = 0, end = 0;  // session frames, [start, end)
    double hz = 0.0;
    double confidence = 1.0;
    bool muted = false;
    bool edited = false;
    bool selected = false;
};

// Semitones from A4, as the note lane counts them.
int semitone_of(double hz);
double semitone_hz(int semitone);

class RootMap {
public:
    void set(std::vector<MapNote> notes);   // sorts, drops what overlaps or is out of range
    void set_found(const std::vector<pitch::RootNote>& found);
    const std::vector<MapNote>& notes() const { return notes_; }
    std::size_t sounding() const;

    void select(std::size_t i, bool extend);
    void select_all();
    void clear_selection();
    bool any_selected() const;

    // Each true when it changed something.
    bool toggle_mute();
    bool delete_selected();
    // Refused whole when one of them would leave the plug-in's range.
    bool shift_selected(int semitones);
    // Held between the neighbours.
    bool set_span(std::size_t i, std::int64_t start, std::int64_t end);
    // A new note at `at`, `length` long or as far as the next one; false inside a note.
    bool add(std::int64_t at, std::int64_t length, double hz);

private:
    std::vector<MapNote> notes_;
};

}  // namespace sonora::ui_root_notes
