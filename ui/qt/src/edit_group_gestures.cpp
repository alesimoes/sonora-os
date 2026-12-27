// SPDX-License-Identifier: GPL-3.0-or-later
//
// The gestures on a clip whose Edit group links it to others (`Drag::linked`,
// edit_group_link.cpp): one trim, one fade length or one move for all of them,
// planned whole and submitted once. A clip that is linked to none goes the
// same way, alone.
#include <algorithm>

#include "edit_controller.h"
#include "edit_controller_detail.h"
#include "edit_fade_plan.h"
#include "edit_shuffle_ops.h"
#include "range_targets.h"

namespace sonora::ui {

using namespace model;
using namespace edit_detail;

// The edge stops where the first of the clips runs out of audio, so they
// still end together.
bool EditController::plan_linked_trims(const std::vector<Id>& ids, Edge edge, Frames to,
                                       std::vector<TrimRegion>& out) const {
    out.clear();
    for (const Id id : ids) {
        const TrackEdit* t = nullptr;
        const Region* r = find_region(snapshot(), id, &t);
        TrimRegion op;
        if (r == nullptr || !resolve_trim(snapshot(), id, edge, to, op)) return false;
        if (mode_ == EditMode::Shuffle && !shuffle_limit_trim(*active(t), *r, op)) return false;
        to = op.to;
        out.push_back(op);
    }
    for (TrimRegion& op : out) op.to = to;
    return !out.empty();
}

void EditController::move_trim(double x) {
    const bool start = drag_.kind == Drag::Kind::TrimStart;
    const Frames delta = view_.frame_at(x) - drag_.press_frame;
    const Frames want = snapped((start ? drag_.orig_start : drag_.orig_end) + delta);
    drag_.start = drag_.orig_start;
    drag_.end = drag_.orig_end;
    drag_.previews.clear();
    std::vector<TrimRegion> ops;
    if (!plan_linked_trims(drag_.linked, start ? Edge::Start : Edge::End, want, ops)) return;
    (start ? drag_.start : drag_.end) = ops.front().to;
    // Shuffle ripples what follows: the overwrite preview below would draw
    // neighbours that are not lost.
    if (mode_ == EditMode::Shuffle) return;
    // What the drop will do to the neighbours, drawn while the edge is still
    // in the hand: apply() is pure, so the preview is the edit itself, applied
    // to a copy nobody else sees.
    for (const TrimRegion& op : ops) {
        Snapshot after;
        std::string ignored;
        const TrackEdit* t = nullptr;
        if (!apply(snapshot(), op, after, ignored) || !find_region(after, op.region, &t)) continue;
        for (const auto& p : t->playlists) {
            if (p->id == t->active_playlist) drag_.previews.push_back(p);
        }
    }
}

bool EditController::release_trim(const Drag& d, std::string& why) {
    const bool start = d.kind == Drag::Kind::TrimStart;
    std::vector<TrimRegion> ops;
    if (!plan_linked_trims(d.linked, start ? Edge::Start : Edge::End, start ? d.start : d.end, ops)) {
        return true;
    }
    if (ops.size() > 1 && refuses_frozen_clips(d.linked, "trimmed", why)) return false;
    return submit_trims(ops, why);
}

bool EditController::refuses_frozen_clips(const std::vector<Id>& ids, const char* nothing_was,
                                          std::string& why) const {
    for (const Id id : ids) {
        const TrackEdit* t = nullptr;
        if (find_region(snapshot(), id, &t) == nullptr) continue;
        if (refuses_frozen(track_index(snapshot(), t->id), nothing_was, why)) return true;
    }
    return false;
}

// Up to the other end's fade on every clip, never through one: the model
// refuses fades that overlap, and a drag stops at the limit rather than
// ending in a refusal.
void EditController::move_fade(double x) {
    const Region* own = find_region(snapshot(), drag_.region);
    if (own == nullptr) return;
    const bool in = drag_.kind == Drag::Kind::FadeIn;
    Frames room = own->length;
    for (const Id id : drag_.linked) {
        const TrackEdit* t = nullptr;
        const Region* r = find_region(snapshot(), id, &t);
        if (r == nullptr) continue;
        const RegionFades f = region_fades(*active(t), *r);
        room = std::min(room, r->length - (in ? taken_at_end(*r, f) : taken_at_start(*r, f)));
    }
    const Frames at = snapped(view_.frame_at(x));
    drag_.fade = std::clamp<Frames>(in ? at - own->position : own->end() - at, 0,
                                    std::max<Frames>(room, 0));
}

bool EditController::release_fade(const Drag& d, std::string& why) {
    const FadeEnd end = d.kind == Drag::Kind::FadeIn ? FadeEnd::In : FadeEnd::Out;
    if (d.linked.size() < 2) return set_region_fade(d.region, end, d.fade, why);
    if (refuses_frozen_clips(d.linked, "faded", why)) return false;
    FadePlan plan;
    for (const Id id : d.linked) {
        const TrackEdit* t = nullptr;
        if (find_region(snapshot(), id, &t) == nullptr) continue;
        std::string reason;
        if (!plan_region_fade(id, end, d.fade, nullptr, plan, reason)) {
            why = t->name + ": " + reason + ". Nothing was faded.";
            return false;
        }
    }
    if (plan.members.empty()) return true;
    return submit_compound(std::move(plan.members), "Fades", "faded", why);
}

// Shuffle ripples each clip's own track by the same move.
bool EditController::shuffle_linked_move(const Drag& d, std::string& why) {
    const std::vector<Id> ids = live_picks(sel_);
    if (refuses_frozen_clips(ids, "moved", why)) return false;
    const Frames delta = d.start - d.orig_start;
    std::vector<Member> members;
    std::vector<int> rows;
    for (const Id id : ids) {
        const TrackEdit* t = nullptr;
        const Region* r = find_region(snapshot(), id, &t);
        const MoveRegion op{t->active_playlist, id, r->position + delta, kNoId};
        std::string reason;
        if (!plan_shuffle_move(op, members, reason)) {
            why = t->name + ": " + reason;
            return false;
        }
        rows.push_back(track_index(snapshot(), t->id));
    }
    if (!submit_compound(std::move(members), "Move", "moved", why)) return false;
    note_shuffle_automation("Move", rows);
    set_picks(ids, d.region, d.track);
    return true;
}

// The Separation grabber pressed inside a selection its Edit group shares: the
// pieces go together, as picked clips or as a range on several tracks do.
bool EditController::press_linked_carry(const Hit& h, const Selection& before, double x, double y) {
    if (mode_ == EditMode::Shuffle || mode_ == EditMode::Spot) return false;   // press_carry refuses
    if (before.autolane >= 0) return false;
    if (before.region != kNoId) {
        const std::vector<Id> unit = linked_unit(h.region);
        if (!before.has_object(h.region) ||
            unit.size() <= unit_of(snapshot(), h.region).size()) {
            return false;
        }
        sel_ = before;
        sel_.objects = unit;
        begin_region_drag(h, x, y, Drag::Kind::Move, Drag::Mode::Object);
        return true;
    }
    const std::vector<int> rows =
        range_targets(before, static_cast<int>(snapshot().edit->tracks.size()));
    if (rows.size() < 2 || rows != linked_rows({h.track})) return false;
    drag_.track = drag_.track_end = h.track;
    drag_.press_x = x;
    drag_.press_y = y;
    drag_.press_frame = view_.frame_at(x);
    return press_range_move(before, h, drag_.press_frame);
}

}  // namespace sonora::ui
