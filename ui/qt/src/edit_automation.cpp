// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Edit window's automation lanes (ADR-0027): which tracks disclose them,
// the mouse gestures on them and Cut, Copy, Paste and Clear on a lane's
// range. The operations themselves are built in automation_edit.cpp.
#include <algorithm>
#include <cmath>

#include "edit_controller.h"

namespace sonora::ui {

using namespace model;

namespace {

std::string lane_label(const TrackEdit& t, AutomationParam p) {
    return t.name + "'s " + lane_name(p) + " lane";
}

}  // namespace

void EditController::refresh_rows() const {
    prune_lane_scales();
    const bool sized = rows_ != nullptr && rows_->active();
    // A sized row may disclose its lanes on its own, so `sized` alone keeps the vectors.
    if (autolanes_open_.empty() && comp_lanes_open_.empty() && !sized) {
        view_.heights.clear();
        view_.tops.clear();
        view_.open.clear();
        view_.lanes.clear();
        return;
    }
    const auto& ts = doc_.snapshot().edit->tracks;
    view_.tops.assign(ts.size() + 1, 0.0);
    view_.open.assign(ts.size(), 0);
    view_.lanes.assign(ts.size(), 0);
    view_.heights.assign(sized ? ts.size() : 0, 0.0);
    double y = 0;
    for (std::size_t i = 0; i < ts.size(); ++i) {
        view_.tops[i] = y;
        const RowSpec spec = sized ? rows_->row(static_cast<int>(i), ts[i]->id) : RowSpec{};
        // A hidden track takes none of its lanes' room either.
        // Open: the operator opened them, or the row is tall enough to show
        // them on its own and the operator has not closed them there.
        const bool open = !spec.hidden && ts[i]->kind != TrackKind::Midi &&
                          (autolanes_open_.count(ts[i]->id) != 0 ||
                           (spec.lanes && autolanes_closed_.count(ts[i]->id) == 0));
        view_.open[i] = open ? 1 : 0;
        view_.lanes[i] = !spec.hidden && comp_lanes_open_.count(ts[i]->id) != 0
                             ? static_cast<std::uint8_t>(take_lane_ids(static_cast<int>(i)).size())
                             : 0;
        const double own = spec.hidden ? 0.0 : view_.track_height * spec.scale;
        if (sized) view_.heights[i] = own;
        y += own + (open ? kLaneCount * view_.autolane_height : 0.0) +
             view_.lanes[i] * view_.comp_lane_height;
    }
    view_.tops[ts.size()] = y;
    seed_lane_scales();
}

bool EditController::autolanes_shown(int index) const {
    const TrackEdit* t = track(index);
    if (t == nullptr || t->kind == TrackKind::Midi) return false;
    if (autolanes_open_.count(t->id) != 0) return true;
    // Disclosed by the row's own height (RowSpec::lanes), unless closed there.
    return rows_ != nullptr && rows_->active() && rows_->row(index, t->id).lanes &&
           autolanes_closed_.count(t->id) == 0;
}

bool EditController::toggle_autolanes(int index, std::string& why) {
    const TrackEdit* t = track(index);
    if (t == nullptr) {
        why = "that track does not exist";
        return false;
    }
    if (t->kind == TrackKind::Midi) {
        why = t->name + " is a MIDI track; it has no audio automation to show";
        return false;
    }
    if (autolanes_shown(index)) {
        // Closing: what the operator opened is forgotten; lanes the row's
        // height opened are closed for that track until it opens them again.
        const bool by_height = autolanes_open_.erase(t->id) == 0;
        if (by_height || autolanes_shown(index)) autolanes_closed_.insert(t->id);
        if (sel_.track == index) sel_.autolane = sel_.point = -1;
    } else {
        // Opening: at a tall height it is the height's again; else the operator's.
        const bool was_closed = autolanes_closed_.erase(t->id) != 0;
        if (!was_closed || !autolanes_shown(index)) autolanes_open_.insert(t->id);
    }
    drag_ = Drag{};
    refresh_rows();
    clamp_scroll();
    return true;
}

const AutomationLane* EditController::selected_lane() const {
    const TrackEdit* t = track(sel_.track);
    if (t == nullptr || sel_.autolane < 0) return nullptr;
    return t->lane(lane_param(sel_.autolane));
}

// --- Cut, Copy, Paste, Clear and Thin on a lane's range ---
//
// A range dragged across tracks covers the same lane (the same parameter)
// on each of them, as Pro Tools' Edit selection covers each track's shown
// view. A track in the range whose lanes are hidden shows no curve, so no
// edit touches it: what the operator did not see is not what changes.

namespace {

std::string joined(const std::vector<std::string>& names) {
    std::string out;
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (i > 0) out += i + 1 == names.size() ? " and " : ", ";
        out += names[i];
    }
    return out;
}

}  // namespace

std::vector<int> EditController::lane_range_tracks(std::vector<std::string>& hidden) const {
    std::vector<int> out;
    const int n = span();
    for (int i = sel_.track; i < sel_.track + n; ++i) {
        if (autolanes_shown(i)) out.push_back(i);
        else if (const TrackEdit* t = track(i)) hidden.push_back(t->name);
    }
    return out;
}

std::string EditController::lane_range_label() const {
    const AutomationParam p = lane_param(sel_.autolane);
    const TrackEdit* t = track(sel_.track);
    if (span() <= 1 && t != nullptr) return lane_label(*t, p);
    return std::string("the selected ") + lane_name(p) + " lanes";
}

bool EditController::submit_lane_ops(std::vector<EditAutomation> ops, const char* gesture,
                                     const char* nothing_was, std::string& why) {
    if (ops.size() == 1) return submit(ops.front(), why);
    std::vector<Member> members;
    members.reserve(ops.size());
    for (EditAutomation& op : ops) members.emplace_back(std::move(op));
    return submit_compound(std::move(members), gesture, nothing_was, why);
}

void EditController::note_lanes_hidden(const char* gesture,
                                       const std::vector<std::string>& tracks) {
    if (tracks.empty()) return;
    const bool one = tracks.size() == 1;
    follow_notice_ = joined(tracks) + (one ? " shows" : " show") +
                     " no automation lanes, so " + gesture + " left " + (one ? "it" : "them") +
                     " alone; show its lanes to include it";
}

bool EditController::automation_copy(bool cut, std::string& why) {
    const char* verb = cut ? "cut" : "copied";
    const TrackEdit* t = track(sel_.track);
    if (t == nullptr) {
        why = std::string("select a track first; nothing was ") + verb;
        return false;
    }
    const AutomationParam p = lane_param(sel_.autolane);
    if (!sel_.has_range()) {
        why = "select a range of " + lane_range_label() + " first; nothing was " + verb;
        return false;
    }
    std::vector<std::string> hidden;
    const std::vector<int> rows = lane_range_tracks(hidden);
    // One slot a covered track, so each clip keeps its place below the first.
    std::vector<AutomationClip> clips(static_cast<std::size_t>(span()));
    std::vector<EditAutomation> ops;
    bool any = false;
    for (int i : rows) {
        const TrackEdit* ti = track(i);
        AutomationClip& clip = clips[static_cast<std::size_t>(i - sel_.track)];
        if (!copy_lane_range(ti->lane(p), sel_.start, sel_.end, clip)) continue;
        any = true;
        EditAutomation op;
        if (cut && clear_range_op(ti->id, *ti->lane(p), sel_.start, sel_.end, op)) {
            ops.push_back(std::move(op));
        }
    }
    if (!any) {
        why = "there is no automation on " + lane_range_label() + "; nothing was " + verb;
        return false;
    }
    if (cut) {
        if (ops.empty()) {
            why = "there is no breakpoint in the selection on " + lane_range_label() +
                  "; nothing was cut";
            return false;
        }
        if (!submit_lane_ops(std::move(ops), "Cut Automation", "cut", why)) return false;
    }
    for (AutomationClip& c : clips) {
        // An empty slot still says what it would have held, for Paste's check.
        c.param = p;
        c.length = sel_.end - sel_.start;
    }
    auto_clips_ = std::move(clips);
    sel_.point = -1;
    note_lanes_hidden(cut ? "Cut" : "Copy", hidden);
    return true;
}

bool EditController::automation_paste(std::string& why) {
    const TrackEdit* t = track(sel_.track);
    if (t == nullptr) {
        why = "select a track first; nothing was pasted";
        return false;
    }
    const bool held = std::any_of(auto_clips_.begin(), auto_clips_.end(),
                                  [](const AutomationClip& c) { return !c.empty(); });
    if (!held) {
        why = "the automation clipboard is empty; copy a range of a lane first";
        return false;
    }
    const AutomationParam p = lane_param(sel_.autolane);
    const AutomationParam had = auto_clips_.front().param;
    if (had != p) {
        why = std::string("the clipboard holds ") + lane_name(had) + " automation; select a " +
              lane_name(had) + " lane to paste it. Nothing was pasted.";
        return false;
    }
    // Pro Tools' order: the first clip on the selected track, each next one
    // on the track below.
    const Frames at = sel_.has_range() ? sel_.start : sel_.insertion;
    const int n = static_cast<int>(snapshot().edit->tracks.size());
    std::vector<EditAutomation> ops;
    std::vector<std::string> hidden;
    std::size_t beyond = 0;
    for (std::size_t k = 0; k < auto_clips_.size(); ++k) {
        if (auto_clips_[k].empty()) continue;
        const int i = sel_.track + static_cast<int>(k);
        if (i >= n) {
            ++beyond;
            continue;
        }
        if (!autolanes_shown(i)) {
            hidden.push_back(track(i)->name);
            continue;
        }
        EditAutomation op;
        if (!paste_op(track(i)->id, auto_clips_[k], at, op)) {
            why = "the automation does not fit there; nothing was pasted";
            return false;
        }
        ops.push_back(std::move(op));
    }
    if (ops.empty()) {
        why = "no track below shows its " + std::string(lane_name(p)) +
              " lane to paste onto; nothing was pasted";
        return false;
    }
    const Frames length = auto_clips_.front().length;
    if (!submit_lane_ops(std::move(ops), "Paste Automation", "pasted", why)) return false;
    sel_.start = sel_.insertion = at;
    sel_.end = at + length;
    sel_.chosen.clear();
    sel_.tracks = std::clamp(static_cast<int>(auto_clips_.size()), 1, n - sel_.track);
    sel_.point = -1;
    follow_notice_.clear();
    note_lanes_hidden("Paste", hidden);
    if (beyond > 0) {
        const bool one = beyond == 1;
        follow_notice_ += (follow_notice_.empty() ? "" : ". ") + std::to_string(beyond) +
                          (one ? " lane" : " lanes") + " of the clipboard had no track to land on and " +
                          (one ? "was" : "were") + " not pasted";
    }
    return true;
}

bool EditController::automation_clear(std::string& why) {
    const TrackEdit* t = track(sel_.track);
    if (t == nullptr) {
        why = "select a track first; nothing was cleared";
        return false;
    }
    const AutomationParam p = lane_param(sel_.autolane);
    const AutomationLane* lane = t->lane(p);
    EditAutomation op;
    if (sel_.point >= 0 && lane != nullptr &&
        static_cast<std::size_t>(sel_.point) < lane->points.size()) {
        delete_point_op(t->id, *lane, static_cast<std::size_t>(sel_.point), op);
        if (!submit(op, why)) return false;
        sel_.point = -1;
        return true;
    }
    if (!sel_.has_range()) {
        why = "select a breakpoint or a range of " + lane_range_label() +
              " first; nothing was cleared";
        return false;
    }
    std::vector<std::string> hidden;
    std::vector<EditAutomation> ops;
    bool any_lane = false;
    for (int i : lane_range_tracks(hidden)) {
        const TrackEdit* ti = track(i);
        const AutomationLane* l = ti->lane(p);
        if (l == nullptr) continue;
        any_lane = true;
        if (clear_range_op(ti->id, *l, sel_.start, sel_.end, op)) ops.push_back(std::move(op));
    }
    if (!any_lane) {
        why = "there is no automation on " + lane_range_label() + "; nothing was cleared";
        return false;
    }
    if (ops.empty()) {
        why = "there is no breakpoint in the selection on " + lane_range_label() +
              "; nothing was cleared";
        return false;
    }
    if (!submit_lane_ops(std::move(ops), "Clear Automation", "cleared", why)) return false;
    note_lanes_hidden("Clear", hidden);
    return true;
}

bool EditController::thin_automation(std::string& why) {
    const TrackEdit* t = track(sel_.track);
    if (!autolane_selected() || t == nullptr || !sel_.has_range()) {
        why = "select a range of an automation lane first; nothing was thinned";
        return false;
    }
    const AutomationParam p = lane_param(sel_.autolane);
    std::vector<std::string> hidden;
    std::vector<EditAutomation> ops;
    for (int i : lane_range_tracks(hidden)) {
        const TrackEdit* ti = track(i);
        const AutomationLane* l = ti->lane(p);
        EditAutomation op;
        if (l != nullptr && thin_range_op(ti->id, *l, sel_.start, sel_.end, op)) {
            ops.push_back(std::move(op));
        }
    }
    if (ops.empty()) {
        why = "there is nothing to thin in the selection on " + lane_range_label() +
              "; nothing was thinned";
        return false;
    }
    if (!submit_lane_ops(std::move(ops), "Thin Automation", "thinned", why)) return false;
    note_lanes_hidden("Thin", hidden);
    return true;
}

bool EditController::write_automation_to_selection(std::string& why) {
    const TrackEdit* t = track(sel_.track);
    if (!autolane_selected() || t == nullptr || !sel_.has_range()) {
        why = "select a range of an automation lane first; nothing was written";
        return false;
    }
    const AutomationParam p = lane_param(sel_.autolane);
    std::vector<std::string> hidden;
    std::vector<EditAutomation> ops;
    for (int i : lane_range_tracks(hidden)) {
        const TrackEdit* ti = track(i);
        const TrackMix* m = snapshot().mix.find(ti->id);
        float v = 0.0f;
        if (m != nullptr && p == AutomationParam::Volume) v = m->gain_db;
        if (m != nullptr && p == AutomationParam::Pan) v = m->pan;
        AutomationLane none;
        none.param = p;
        const AutomationLane* l = ti->lane(p);
        EditAutomation op;
        if (write_range_op(ti->id, l != nullptr ? *l : none, sel_.start, sel_.end, v, op)) {
            ops.push_back(std::move(op));
        }
    }
    if (ops.empty()) {
        why = "the selection on " + lane_range_label() + " cannot be written; nothing was written";
        return false;
    }
    if (!submit_lane_ops(std::move(ops), "Write Automation to Selection", "written", why)) {
        return false;
    }
    note_lanes_hidden("Write", hidden);
    return true;
}

bool EditController::snapshot_automation(std::string& why) {
    const TrackEdit* t = track(sel_.track);
    if (t == nullptr) {
        why = "select a track first; no snapshot was taken";
        return false;
    }
    const AutomationParam p = lane_param(event_lane_);
    std::vector<EditAutomation> ops;
    for (const int i : chosen_tracks()) {
        const TrackEdit* ti = track(i);
        if (ti == nullptr) continue;
        const TrackMix* m = snapshot().mix.find(ti->id);
        float v = 0.0f;
        if (m != nullptr && p == AutomationParam::Volume) v = m->gain_db;
        if (m != nullptr && p == AutomationParam::Pan) v = m->pan;
        const AutomationLane* l = ti->lane(p);
        if (l != nullptr && l->points.size() >= kMaxAutomationPoints) continue;
        ops.push_back(add_point_op(ti->id, p, sel_.insertion, v));
    }
    if (ops.empty()) {
        why = "the lane is full; no snapshot was taken";
        return false;
    }
    return submit_lane_ops(std::move(ops), "Snapshot Automation", "taken", why);
}

const AutomationLane* EditController::event_points() const {
    const TrackEdit* t = track(sel_.track);
    return t == nullptr ? nullptr : t->lane(lane_param(event_lane_));
}

bool EditController::event_edit(std::size_t row, Frames at, float value, std::string& why) {
    const TrackEdit* t = track(sel_.track);
    const AutomationLane* l = event_points();
    EditAutomation op;
    if (!std::isfinite(value)) {
        why = "the value must be a finite number; the event was not changed";
        return false;
    }
    if (t == nullptr || l == nullptr || !move_point_op(t->id, *l, row, at, value, op)) {
        why = "that event is no longer in the lane";
        return false;
    }
    // Typing back what is there is no edit, so no undo step.
    if (moved_point(*l, row, at, value) == l->points[row]) return true;
    return submit(op, why);
}

bool EditController::event_delete(std::size_t row, std::string& why) {
    const TrackEdit* t = track(sel_.track);
    const AutomationLane* l = event_points();
    EditAutomation op;
    if (t == nullptr || l == nullptr || !delete_point_op(t->id, *l, row, op)) {
        why = "that event is no longer in the lane";
        return false;
    }
    sel_.point = -1;
    return submit(op, why);
}

}  // namespace sonora::ui
