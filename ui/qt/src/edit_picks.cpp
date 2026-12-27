// SPDX-License-Identifier: GPL-3.0-or-later
//
// Several clips picked with Shift or Ctrl (the Grabber, Time and Object, and
// the Smart Tool's lower half; ADR-0376 update): the clicks that add and
// remove them and the drag that carries them all. edit_picks_transfer.cpp
// drops them on other tracks, edit_picks_edits.cpp deletes and copies them.
#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

#include "edit_controller.h"
#include "edit_controller_detail.h"
#include "range_targets.h"

namespace sonora::ui {

using namespace model;
using namespace edit_detail;

namespace {

bool contains(const std::vector<Id>& ids, Id id) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

bool shuffle_or_spot(EditMode m) { return m == EditMode::Shuffle || m == EditMode::Spot; }

std::string object_refusal(EditMode m) {
    return std::string("Object moves clips in Slip and Grid; ") +
           (m == EditMode::Shuffle ? "Shuffle would have to ripple each track separately"
                                   : "Spot asks where a clip starts, one clip at a time") +
           ". Nothing was moved.";
}

}  // namespace

// The picked clips that still exist, or, with nothing picked, the selected
// clip (whole with its group or loop): what a Shift-click adds to.
std::vector<Id> EditController::live_picks(const Selection& s) const {
    std::vector<Id> out;
    if (s.picking()) {
        for (const Id id : s.objects) {
            if (find_region(snapshot(), id) != nullptr) out.push_back(id);
        }
    } else if (s.region != kNoId && find_region(snapshot(), s.region) != nullptr) {
        out = unit_of(snapshot(), s.region);
    }
    return out;
}

bool EditController::selection_holds(Id region, int track, Frames at) const {
    if (contains(live_picks(sel_), region)) return true;
    if (!sel_.has_range() || at < sel_.start || at >= sel_.end) return false;
    const int n = static_cast<int>(snapshot().edit->tracks.size());
    const std::vector<int> rows = range_targets(sel_, n);
    return std::find(rows.begin(), rows.end(), track) != rows.end();
}

void EditController::set_picks(const std::vector<Id>& ids, Id primary, int fallback_track) {
    sel_.objects.clear();
    sel_.picked.clear();
    sel_.chosen.clear();
    sel_.tracks = 1;
    sel_.autolane = sel_.point = -1;
    const TrackEdit* t = nullptr;
    const Region* r = ids.empty() ? nullptr : find_region(snapshot(), primary, &t);
    if (r == nullptr) {
        sel_.region = kNoId;
        sel_.track = fallback_track;
        sel_.start = sel_.end = sel_.insertion;
        return;
    }
    sel_.track = track_index(snapshot(), t->id);
    sel_.region = r->id;
    sel_.start = sel_.insertion = r->position;
    sel_.end = r->end();
    // One clip, or one group, is just the selected clip, except under the
    // Object grabber, which keeps what was picked. An Edit group's clips are
    // more than one, and are lit and edited as picks.
    const std::vector<Id> unit = unit_of(snapshot(), r->id);
    const bool more = std::any_of(ids.begin(), ids.end(),
                                  [&unit](Id id) { return !contains(unit, id); });
    if (more || (tool_ == Tool::Grab && grab_mode_ == GrabMode::Object)) sel_.objects = ids;
}

// Pressed with the Grabber or on the lower half of a clip with the Smart
// Tool. `handled` false leaves the press to the ordinary one-clip gestures.
bool EditController::press_picks(const Hit& h, const Selection& before, double x, double y,
                                 std::string& why, bool& handled) {
    handled = false;
    if (!picks_tool()) return true;
    const bool object = tool_ == Tool::Grab && grab_mode_ == GrabMode::Object;
    const bool modifier = drag_shift_ || free_values_;   // Shift or Ctrl; Alt only copies
    if (h.region == kNoId) {
        if (object && modifier) {   // a miss keeps what was picked
            sel_ = before;
            handled = true;
        }
        return true;
    }
    if (tool_ == Tool::Smart && h.zone != HitZone::Body) {
        // A trim, a fade or a range as ever; a click that picks nothing
        // leaves the picks (release).
        // An Edit group's clips are one selection, which Shift extends.
        if (modifier && before.picking() && !linked_only(before)) keep_picks_ = before;
        return true;
    }
    const Frames at = view_.frame_at(x);
    bool in_range = before.region == kNoId && before.has_range() && at >= before.start &&
                    at < before.end;
    if (in_range) {
        const int n = static_cast<int>(snapshot().edit->tracks.size());
        const std::vector<int> rows = range_targets(before, n);
        in_range = std::find(rows.begin(), rows.end(), h.track) != rows.end();
    }
    // Shift or Ctrl inside a selected range keep what they do to a range drag.
    if (modifier && in_range) return true;
    const std::vector<Id> base = live_picks(before);
    // With what its Edit group links: they are picked and dropped together.
    const std::vector<Id> unit = linked_unit(h.region);
    const bool linked = unit.size() > unit_of(snapshot(), h.region).size();
    const bool picked = contains(base, h.region);
    const bool others = std::any_of(base.begin(), base.end(),
                                    [&unit](Id id) { return !contains(unit, id); });
    const auto carry = [&](const std::vector<Id>& set, Drag::Click click) {
        sel_ = before;
        sel_.objects = set;
        sel_.picked.clear();
        sel_.track = h.track;
        sel_.tracks = 1;
        sel_.autolane = sel_.point = -1;
        begin_region_drag(h, x, y, Drag::Kind::Move, Drag::Mode::Object);
        drag_.click = click;
        drag_.base = base;
        handled = true;
    };
    if (!modifier) {
        if (object) {
            handled = true;
            if (shuffle_or_spot(mode_)) {
                why = object_refusal(mode_);
                drag_ = Drag{};
                return false;
            }
            carry(picked && before.picking() ? base : unit, Drag::Click::Only);
        } else if (picked && others && mode_ != EditMode::Spot) {
            carry(base, Drag::Click::Only);
        } else if (linked && mode_ != EditMode::Spot &&
                   !(in_range && mode_ != EditMode::Shuffle)) {
            // Inside a range the press drags the range, except in Shuffle.
            carry(unit, Drag::Click::Only);
        }
        return true;
    }
    if (mode_ == EditMode::Spot) {   // Spot never drags: the click is the pick
        sel_ = before;
        Drag click;
        click.base = base;
        click.region = h.region;
        click.track = h.track;
        click.click = Drag::Click::Toggle;
        release_pick_click(click);
        handled = true;
        return true;
    }
    if (object && drag_shift_ && !picked) {
        std::vector<Id> set = base;
        for (const Id id : unit) set.push_back(id);
        carry(set, Drag::Click::None);
        drag_.added = true;
    } else if (picked && others) {
        carry(base, Drag::Click::Toggle);
    } else if (linked) {
        carry(unit, Drag::Click::Toggle);
    } else {
        // One clip in the hand: the ordinary move (Ctrl copies, Shift holds
        // the time, ADR-0375). Only a click without a drag picks.
        sel_ = before;
        sel_.objects.clear();
        sel_.picked.clear();
        sel_.track = h.track;
        sel_.tracks = 1;
        sel_.autolane = sel_.point = -1;
        begin_region_drag(h, x, y, Drag::Kind::Move, Drag::Mode::None);
        drag_.click = Drag::Click::Toggle;
        drag_.base = base;
        handled = true;
    }
    return true;
}

void EditController::release_pick_click(const Drag& d) {
    const std::vector<Id> unit = linked_unit(d.region);
    if (d.click == Drag::Click::Only) {
        set_picks(unit, d.region, d.track);
        return;
    }
    std::vector<Id> set = d.base;
    Id primary = d.region;
    if (contains(set, d.region)) {
        for (const Id id : unit) set.erase(std::remove(set.begin(), set.end(), id), set.end());
        primary = set.empty() ? kNoId : set.back();
    } else {
        for (const Id id : unit) set.push_back(id);
    }
    set_picks(set, primary, d.track);
}

void EditController::move_picks_drag(double x, double y) {
    if (std::abs(x - drag_.press_x) >= kDragSlopPx) drag_.moved = true;
    const int n = static_cast<int>(snapshot().edit->tracks.size());
    drag_.row_to = drop_row(view_, y, drag_.track, n);
    if (drag_.off_row()) drag_.moved = true;
    if (!drag_.moved) return;
    drag_.copy = drag_alt_ != free_values_;
    // Shift holds the time, but not when it was the Shift that picked the
    // clip; so does a drop on another row inside the dead zone.
    const bool hold = (drag_shift_ && !drag_.added) ||
                      (drag_.off_row() && std::abs(x - drag_.press_x) < kClipDeadZonePx);
    drag_.caught = Drag::Caught::None;
    Frames delta = 0;
    if (!hold) {
        delta = placed(drag_.orig_start + (view_.frame_at(x) - drag_.press_frame)) -
                drag_.orig_start;
    }
    // The set stops at the session start rather than being refused.
    for (const Id id : sel_.objects) {
        if (const Region* r = find_region(snapshot(), id)) delta = std::max(delta, -r->position);
    }
    drag_.start = drag_.orig_start + delta;
    drag_.end = drag_.orig_end + delta;
    drag_.last_x = x;
    drag_.last_y = y;
}

bool EditController::release_picks_drag(const Drag& d, std::string& why) {
    refresh_rows();
    const Frames delta = d.start - d.orig_start;
    const int rows = d.row_to < 0 ? 0 : visible_steps(view_, d.track, d.row_to);
    if (rows == 0 && delta == 0) return true;
    // One clip and its Edit group's move as the clip alone would: Shuffle
    // ripples each track, and Spot places them where it was asked to.
    const bool as_one = linked_only() && rows == 0 && !d.copy;
    if (as_one && mode_ == EditMode::Shuffle) return shuffle_linked_move(d, why);
    if (shuffle_or_spot(mode_) && !as_one) {
        why = std::string("picked clips move together in Slip and Grid, not in ") +
              (mode_ == EditMode::Shuffle ? "Shuffle" : "Spot") + ". Nothing was moved.";
        return false;
    }
    if (rows != 0 || d.copy) return transfer_picks(d, rows, why);
    struct Pick {
        const TrackEdit* track;
        const Region* region;
    };
    std::vector<Id> ids;
    for (const Id id : live_picks(sel_)) {
        for (const Id member : unit_of(snapshot(), id)) {
            if (!contains(ids, member)) ids.push_back(member);
        }
    }
    std::vector<Pick> picked;
    for (const Id id : ids) {
        const TrackEdit* t = nullptr;
        const Region* r = find_region(snapshot(), id, &t);
        if (active(t)->freeze) {   // one frozen clip refuses the whole gesture
            why = t->name + " is frozen; unfreeze it first. Nothing was moved.";
            return false;
        }
        picked.push_back({t, r});
    }
    // The leading clip goes first, so a clip never lands on one that has not
    // yet moved away.
    std::sort(picked.begin(), picked.end(), [delta](const Pick& a, const Pick& b) {
        return delta > 0 ? a.region->position > b.region->position
                         : a.region->position < b.region->position;
    });
    std::vector<Member> members;
    std::map<const TrackEdit*, std::vector<LaneMove>> rides;
    std::vector<Member> joints;
    for (const Pick& p : picked) {
        const Frames to = p.region->position + delta;
        MoveRegion op{p.track->active_playlist, p.region->id, to, kNoId};
        // Landing inside a clip that is not moving splits it.
        for (const Region& o : active(p.track)->regions) {
            if (!contains(ids, o.id) && o.position < to && o.end() > to + p.region->length) {
                op.split_right_id = doc_.reserve_id();
            }
        }
        members.push_back(op);
        // A crossfade between two clips that both move breaks with the first
        // move; it is put back once both have arrived.
        for (const Crossfade& x : active(p.track)->crossfades) {
            if (x.left == p.region->id && contains(ids, x.right)) {
                joints.push_back(SetCrossfade{p.track->active_playlist, x});
            }
        }
        rides[p.track].push_back({p.region->position, p.region->end(), to});
    }
    for (Member& joint : joints) members.push_back(std::move(joint));
    std::vector<std::string> left_all;
    if (automation_follows_edit_) {
        for (auto& [t, moves] : rides) {
            std::vector<const AutomationLane*> left;
            for (EditAutomation& f : follow_moves_ops(*t, std::move(moves), &left)) {
                members.push_back(std::move(f));
            }
            for (std::string& n : lane_labels(*t, left)) left_all.push_back(std::move(n));
        }
    }
    if (members.empty()) return true;
    // One Compound: anything the model refuses refuses the whole gesture.
    if (!submit_compound(std::move(members), "Move Clips", "moved", why)) return false;
    note_left_behind("Move", left_all);
    set_picks(ids, d.region, d.track);
    return true;
}

}  // namespace sonora::ui
