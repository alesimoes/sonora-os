// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Edit window's gesture in progress.
#pragma once

#include <algorithm>
#include <cstdint>
#include <memory>
#include <vector>

#include "model_access.h"
#include "sample_view.h"

namespace sonora::ui {

// A gesture in progress: interface state, drawn outside the model until the
// release turns it into one operation (timeline-model.md).
struct Drag {
    // Point: a breakpoint added or moved; Stroke: the Pencil's line.
    // ClipGain: the clip gain line, up or down (edit_clip_gain_drag.cpp).
    // Swipe: a range dragged across a take lane (`lane` its playlist).
    // Pencil: the Pencil on a clip's waveform at sample zoom (ADR-0096).
    enum class Kind { None, Move, TrimStart, TrimEnd, Range, FadeIn, FadeOut, Point, Stroke, Swipe,
                      Pencil, Loop, Crossfade, ClipGain };
    Kind kind = Kind::None;
    // What a Trim or Grabber sub-mode makes of the kind above (ADR-0376):
    // Stretch is a TrimEnd that sends an elastic ratio, LoopTrim a Loop that
    // also unloops when dragged back, Separate a Range inside one clip,
    // Object a Move of every picked clip.
    enum class Mode { None, Stretch, LoopTrim, Separate, Object };
    Mode mode = Mode::None;
    // Multi-clip picking (edit_picks.cpp): what letting go without a drag
    // does, the picks as they were at the press, and whether the press itself
    // added the clip (the Object grabber's Shift).
    enum class Click { None, Toggle, Only };
    Click click = Click::None;
    std::vector<model::Id> base;
    bool added = false;
    // Such a press left the click slop, sideways or for another row.
    bool slid = false;
    model::Id lane = 0;
    // An automation gesture: its lane (-1 for the others); the point it
    // holds (-1 for a new one) and where it would be left; or the stroke
    // drawn so far.
    int autolane = -1;
    int point = -1;
    model::AutomationPoint at_point;
    std::vector<model::AutomationPoint> stroke;
    int track = -1;
    model::Id region = kNoId;
    model::Frames press_frame = 0;
    double press_x = 0, press_y = 0;
    model::Frames orig_start = 0, orig_end = 0;
    model::Frames start = 0, end = 0;  // the preview
    // A Range drag's other end: the lane under the pointer, so the range
    // covers every track from `track` to it.
    int track_end = -1;
    bool moved = false;
    // A body drag pressed inside the selected range: the drop moves the
    // range on every target track (shift_range), not the one region.
    bool range = false;
    // That drag's destination row (the lane under the pointer) and whether
    // Alt makes it a copy (ADR-0368): a drop on another row is transfer_range.
    int row_to = -1;
    bool copy = false;
    // A whole-clip drag (not a range) whose drop is another track (ADR-0375).
    bool off_row() const { return !range && row_to >= 0 && row_to != track; }
    double last_x = 0, last_y = 0;   // where the pointer last was, for a key change
    // A fade drag's length as the drop would set it; 0 removes the fade.
    model::Frames fade = 0;
    // A ClipGain drag: what the drop would add, in dB; `range` then says it
    // is the selected range's alone.
    float gain_db = 0.0f;
    // A move held by the marked point (edit_mark.cpp): by the clip's start, or
    // by the point it was grabbed at.
    enum class Caught { None, Start, Grab };
    Caught caught = Caught::None;
    // A Loop drag: the whole repeats the drop would lay (0 lays none).
    int loops = 0;
    // A trim's playlist as the drop would leave it, neighbours overwritten;
    // none when there is nothing to show beyond start and end.
    // One for each track the trim reaches (`linked`).
    std::vector<std::shared_ptr<const model::Playlist>> previews;
    const model::Playlist* preview_of(model::Id playlist) const {
        for (const auto& p : previews) {
            if (p->id == playlist) return p.get();
        }
        return nullptr;
    }
    // A trim or a fade: every clip it changes, `region` first and the ones its
    // Edit group links after it (edit_group_link.cpp).
    std::vector<model::Id> linked;
    bool holds(model::Id id) const {
        return id == region || std::find(linked.begin(), linked.end(), id) != linked.end();
    }
    // A Range or Crossfade drag: the tracks the drop will select.
    std::vector<int> rows;
    // A Pencil stroke on `region`: the pointer positions so far, the preview,
    // and the region channel it draws (from 0; the lane it was pressed on).
    std::vector<PencilPosition> pencil;
    uint16_t channel = 0;
};

}  // namespace sonora::ui
