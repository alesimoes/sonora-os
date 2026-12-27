// SPDX-License-Identifier: GPL-3.0-or-later
//
// Moving notes in time (ADR-0398): plain functions over the note list. A note
// that touches its neighbour drags the shared edge along, so no hole opens;
// a move goes only as far as the notes around it leave room.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "sonora/ui_pitch/edit_note.h"

namespace sonora::ui_pitch {

// Where one note's edges are to go: new move_start and move_end, in frames.
struct TimeMove {
    int note = 0;
    int64_t start = 0;
    int64_t end = 0;
};

// The span of the take the notes live in.
struct TimeRoom {
    uint64_t length = 0;
    uint32_t rate = 0;
};

// A note is stretched or squeezed by hand to at most this many times.
inline constexpr int64_t kMostStretch = 3;
// Past this it is warned about.
inline constexpr double kWarnStretch = 1.5;

// `share` (0..1) of the way from where the notes are to where `moves` puts
// them. `moves` are in note order.
std::vector<EditNote> with_moves(std::vector<EditNote> notes, const std::vector<TimeMove>& moves,
                                 double share);
bool times_fit(const std::vector<EditNote>& notes, const TimeRoom& room);
// The largest share that fits; 1 when all of it does.
double largest_share(const std::vector<EditNote>& notes, const std::vector<TimeMove>& moves,
                     const TimeRoom& room);
// All of the moves where they fit; where they do not, each as far as it can
// go, in order. `clipped` counts those that fell short.
std::vector<EditNote> move_each(const std::vector<EditNote>& notes,
                                const std::vector<TimeMove>& moves, const TimeRoom& room,
                                std::size_t& clipped);

}  // namespace sonora::ui_pitch
