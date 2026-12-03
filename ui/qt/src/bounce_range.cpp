// SPDX-License-Identifier: GPL-3.0-or-later
#include "bounce_range.h"

#include <cstdio>

#include "bounce_range_markers.h"
#include "transport_model.h"

namespace sonora::ui {

using model::Frames;

namespace {

constexpr const char* kEmpty = "There is nothing to bounce: the range is empty.";

// The bounds the choice names; false with `why` when it names none.
bool pick_bounds(const BounceRangeInput& in, const model::SessionSettings& s, Frames& a,
                 Frames& b, std::string& why) {
    switch (in.kind) {
        case BounceRangeKind::Whole:
            a = 0;
            b = in.session_end;
            why = "There is nothing to bounce: the session has no audio.";
            return b > a;
        case BounceRangeKind::Selection:
            a = in.selection_start;
            b = in.selection_end;
            why = "No selection: select a range in the Edit window.";
            return b > a;
        case BounceRangeKind::Loop:
            a = in.loop_start;
            b = in.loop_end;
            why = "No loop range is set.";
            return b > a;
        case BounceRangeKind::Custom:
            if (!parse_time(in.format, in.custom_start, s, a, why)) {
                why = "Start: " + why;
                return false;
            }
            if (!parse_time(in.format, in.custom_end, s, b, why)) {
                why = "End: " + why;
                return false;
            }
            why = kEmpty;
            return b > a;
        case BounceRangeKind::Marker:
            return bounce_marker_bounds(in.markers, in.marker, in.session_end, a, b, why);
    }
    return false;
}

const char* kind_label(BounceRangeKind k) {
    switch (k) {
        case BounceRangeKind::Selection: return "selection";
        case BounceRangeKind::Loop: return "loop range";
        case BounceRangeKind::Custom: return "custom range";
        default: return "whole session";
    }
}

// "marker \"bounce\"": the title names the marker, not only its times.
std::string label_of(const BounceRangeInput& in) {
    if (in.kind != BounceRangeKind::Marker) return kind_label(in.kind);
    for (const model::Marker& m : in.markers) {
        if (m.id == in.marker) return "marker \"" + m.name + "\"";
    }
    return "marker";
}

// The roll fields: seconds, refused as text when not a length.
bool seconds_field(const std::string& text, uint32_t rate, const char* name, Frames& out,
                   std::string& why) {
    if (parse_roll_text(text, rate, out, why)) return true;
    why = std::string(name) + ": " + why;
    return false;
}

}  // namespace

BounceRangeKind parse_bounce_range_kind(const std::string& w) {
    if (w == "selection") return BounceRangeKind::Selection;
    if (w == "loop") return BounceRangeKind::Loop;
    if (w == "custom") return BounceRangeKind::Custom;
    if (w == "marker") return BounceRangeKind::Marker;
    return BounceRangeKind::Whole;
}

std::string bounce_stamp_time(Frames f, uint32_t rate) {
    const int64_t ms = (rate == 0 || f < 0) ? 0 : static_cast<int64_t>(f) * 1000 / rate;
    char buf[48];
    std::snprintf(buf, sizeof buf, "%02lldm%02llds%03lld", static_cast<long long>(ms / 60000),
                  static_cast<long long>(ms / 1000 % 60), static_cast<long long>(ms % 1000));
    return buf;
}

BounceRangePlan plan_bounce_range(const BounceRangeInput& in, const model::SessionSettings& s) {
    BounceRangePlan p;
    p.selection_available = in.selection_end > in.selection_start;
    p.loop_available = in.loop_end > in.loop_start;
    p.markers_available = !in.markers.empty();
    p.label = label_of(in);
    const uint32_t rate = s.sample_rate;
    Frames a = 0, b = 0;
    if (!pick_bounds(in, s, a, b, p.why)) return p;
    p.why.clear();
    Frames tail = 0;
    p.tail_on = in.tail == 1 || (in.tail < 0 && in.kind != BounceRangeKind::Whole);
    if (p.tail_on && !seconds_field(in.tail_text, rate, "Tail length", tail, p.why)) return p;
    if (!seconds_field(in.preroll_text, rate, "Warm-up", p.preroll, p.why)) return p;
    p.start = a;
    p.end = (in.kind == BounceRangeKind::Whole && !p.tail_on) ? 0 : b + tail;
    const Frames last = p.end == 0 ? b : p.end;
    p.length = last - a;
    p.start_text = format_time(in.format, a, s);
    p.end_text = format_time(in.format, b, s);
    p.length_text = format_min_sec(p.length, rate);
    if (p.start != 0 || p.end != 0) {
        p.stamp = bounce_stamp_time(p.start, rate) + "-" + bounce_stamp_time(last, rate);
    }
    if (in.kind != BounceRangeKind::Whole) {
        p.label += " " + p.start_text + " - " + p.end_text;
    }
    p.ok = true;
    return p;
}

}  // namespace sonora::ui
