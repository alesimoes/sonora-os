// SPDX-License-Identifier: GPL-3.0-or-later
//
// The mouse gestures on an automation lane (ADR-0027): press, drag and
// release of a breakpoint, a pencil stroke or a range. Split out of
// edit_automation.cpp; the lane list and the range edits stay there.
#include <algorithm>
#include <cmath>

#include "edit_controller.h"

namespace sonora::ui {

using namespace model;

namespace {

constexpr double kPointHitPx = 7.0;  // how near a press must be to take a breakpoint

}  // namespace

bool EditController::press_autolane(const Hit& h, double x, double y, std::string&) {
    const TrackEdit* t = track(h.track);
    if (t == nullptr) return true;
    const AutomationParam p = lane_param(h.autolane);
    const AutomationLane* lane = t->lane(p);
    const Frames f = std::max<Frames>(0, view_.frame_at(x));
    const LaneScale scale = lane_scale(h.track, h.autolane);
    const float position = view_.autolane_position(h.track, h.autolane, y);
    const float value = scale.snap(scale.value(position), free_values_);
    event_lane_ = h.autolane;   // the Event List follows the lane being worked
    drag_.track = drag_.track_end = h.track;
    drag_.autolane = h.autolane;
    drag_.press_x = x;
    drag_.press_y = y;
    drag_.press_frame = f;
    sel_.region = kNoId;

    switch (tool_) {
        case Tool::Select:
            drag_.kind = Drag::Kind::Range;
            set_insertion(f);
            sel_.autolane = h.autolane;
            drag_.press_frame = sel_.insertion;
            drag_.start = drag_.end = sel_.insertion;
            return true;
        case Tool::Pencil:
            drag_.kind = Drag::Kind::Stroke;
            drag_.stroke = {{f, value}};
            sel_.insertion = f;
            sel_.start = sel_.end = f;
            sel_.autolane = h.autolane;
            return true;
        case Tool::Smart:
        case Tool::Grab: {
            drag_.kind = Drag::Kind::Point;
            const double slop_position = kPointHitPx / (view_.autolane_height - 2 * kAutolaneInset);
            drag_.point = point_near_in_window(lane, scale, f, position, kPointHitPx * view_.fpp,
                                               slop_position);
            if (drag_.point >= 0) {
                drag_.at_point = lane->points[static_cast<std::size_t>(drag_.point)];
                sel_.insertion = drag_.at_point.at;
            } else {
                drag_.at_point = {snapped(f), value};
                sel_.insertion = drag_.at_point.at;
            }
            sel_.start = sel_.end = sel_.insertion;
            sel_.autolane = h.autolane;
            sel_.point = drag_.point;
            return true;
        }
        case Tool::Zoomer:
        case Tool::Scrubber:
        case Tool::Trim:
            drag_ = Drag{};
            return true;
    }
    return true;
}

void EditController::move_autolane(double x, double y) {
    const TrackEdit* t = track(drag_.track);
    if (t == nullptr) return;
    const AutomationParam p = lane_param(drag_.autolane);
    const Frames f = std::max<Frames>(0, view_.frame_at(x));
    const LaneScale scale = lane_scale(drag_.track, drag_.autolane);
    const float value =
        scale.snap(scale.value(view_.autolane_position(drag_.track, drag_.autolane, y)),
                   free_values_);
    if (drag_.kind == Drag::Kind::Stroke) {
        // Free in time: the stroke follows the pointer, not the grid. Its values
        // snap to the lane's step unless Ctrl is down.
        if (drag_.moved && drag_.stroke.size() < kMaxAutomationPoints) {
            drag_.stroke.push_back({f, value});
        }
        return;
    }
    if (drag_.point >= 0) {
        if (!drag_.moved) return;
        const AutomationLane* lane = t->lane(p);
        if (lane == nullptr || static_cast<std::size_t>(drag_.point) >= lane->points.size()) return;
        drag_.at_point = moved_point(*lane, static_cast<std::size_t>(drag_.point), snapped(f), value);
        return;
    }
    drag_.at_point = {snapped(f), value};
}

bool EditController::release_autolane(const Drag& d, std::string& why) {
    const TrackEdit* t = track(d.track);
    if (t == nullptr) return true;
    const Id id = t->id;
    const AutomationParam p = lane_param(d.autolane);
    sel_.track = d.track;
    sel_.tracks = 1;
    sel_.autolane = d.autolane;

    EditAutomation op;
    AutomationPoint left = d.at_point;
    if (d.kind == Drag::Kind::Stroke) {
        if (!stroke_op(id, p, d.stroke, op)) return true;
        if (!submit(op, why)) return false;
        sel_.insertion = sel_.start = op.from;
        sel_.end = op.to - op.from > 1 ? op.to : op.from;
        sel_.point = -1;
        return true;
    }
    const AutomationLane* lane = t->lane(p);
    if (d.point >= 0) {
        sel_.point = d.point;
        if (!d.moved) return true;
        if (lane == nullptr || static_cast<std::size_t>(d.point) >= lane->points.size()) return true;
        const std::size_t i = static_cast<std::size_t>(d.point);
        left = moved_point(*lane, i, d.at_point.at, d.at_point.value);
        if (left == lane->points[i]) return true;
        if (!move_point_op(id, *lane, i, left.at, left.value, op)) return true;
    } else {
        op = add_point_op(id, p, d.at_point.at, d.at_point.value);
        left = op.points.front();
    }
    if (!submit(op, why)) return false;
    sel_.point = -1;
    if (const TrackEdit* now = track(d.track)) {
        if (const AutomationLane* l = now->lane(p)) {
            for (std::size_t i = 0; i < l->points.size(); ++i) {
                if (l->points[i] == left) {
                    sel_.point = static_cast<int>(i);
                    break;
                }
            }
        }
    }
    sel_.insertion = sel_.start = sel_.end = left.at;
    return true;
}

}  // namespace sonora::ui
