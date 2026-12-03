// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Bounce window's RANGE block as mix.bounce's start, end and preroll
// (ADR-0302). Pure and Qt-free: the selection, the loop range and the
// session's end come in as numbers, so a test needs no window. The engine
// owns the rule of what [start, end) renders; this decides what is asked and
// says it before OK, so an empty range is refused in the dialog and not only
// by the engine.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sonora/model/model.h"
#include "time_format.h"

namespace sonora::ui {

enum class BounceRangeKind { Whole, Selection, Loop, Custom, Marker };

// "whole", "selection", "loop", "custom" or "marker"; anything else is Whole.
BounceRangeKind parse_bounce_range_kind(const std::string& word);

// Tail: -1 follows the range (on for a part of the session, off for the whole
// one, whose end 0 already means "to the last region" and keeps the argument
// of a plain bounce), 0 off, 1 on.
struct BounceRangeInput {
    BounceRangeKind kind = BounceRangeKind::Whole;
    model::Frames selection_start = 0, selection_end = 0;
    model::Frames loop_start = 0, loop_end = 0;
    model::Frames session_end = 0;
    std::string custom_start, custom_end;
    // Marker: the session's markers and the one picked (bounce_range_markers.h).
    std::vector<model::Marker> markers;
    model::Id marker = 0;
    int tail = -1;
    std::string tail_text = "3";
    std::string preroll_text = "2";
    TimeFormat format = TimeFormat::BarsBeats;
};

struct BounceRangePlan {
    bool ok = false;
    std::string why;                 // why not, for the dialog and the OK button
    model::Frames start = 0;         // as sent
    model::Frames end = 0;           // as sent: tail included, 0 = last region
    model::Frames preroll = 0;
    model::Frames length = 0;        // what the file will hold
    std::string start_text, end_text;  // in `format`, the range without its tail
    std::string length_text;         // "0:12.4"
    std::string stamp;               // "00m12s300-00m24s800", empty for the whole session
    std::string label;               // title: "whole session", "selection 5|1|000 - 7|1|000"
    bool tail_on = false;
    bool selection_available = false;
    bool loop_available = false;
    bool markers_available = false;
};

// "00m12s300": file-safe, never a colon, minutes grow past 99.
std::string bounce_stamp_time(model::Frames f, uint32_t rate);
BounceRangePlan plan_bounce_range(const BounceRangeInput& in, const model::SessionSettings& s);

}  // namespace sonora::ui
