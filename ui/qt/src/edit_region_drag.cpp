// SPDX-License-Identifier: GPL-3.0-or-later
//
// A whole clip dragged to another track, or copied with Ctrl or Alt
// (ADR-0375), the commonest edit gesture in the workflow we follow
// (ADR-0004). It reuses ADR-0368's members: the clip is copied with
// copy_range, the destination cleared under each piece with clear_range and
// the piece placed with paste_clip, so a cross-track move needs no new
// model operation and no protocol change. Removal, clearing and placing are
// one Compound: one undo step restores both tracks.
#include <algorithm>
#include <cmath>

#include "edit_clipboard.h"
#include "edit_controller.h"
#include "edit_controller_detail.h"
#include "range_targets.h"

namespace sonora::ui {

using namespace model;
using namespace edit_detail;

namespace {

// How far the pointer may wander sideways while a clip goes to another row
// before the drop moves it in time too: as a range drag (ADR-0368).
constexpr double kClipDeadZonePx = 6.0;

struct PieceSpan {
    Frames a = 0, b = 0;
};

std::string channels_name(std::uint16_t channels) {
    if (channels == 1) return "mono";
    if (channels == 2) return "stereo";
    return std::to_string(channels) + "-channel";
}

// The clip and what moves with it: its group or loop (ADR-0052), or itself.
std::vector<const Region*> unit_regions(const Playlist& p, const Region& r) {
    std::vector<const Region*> out;
    for (const Region& m : p.regions) {
        if (m.id == r.id || (r.clip_group != 0 && m.clip_group == r.clip_group)) out.push_back(&m);
    }
    return out;
}

// The spans the pieces cover at their new place, joined where they meet, so
// the destination is cleared under the pieces and never across a group's gap.
std::vector<PieceSpan> covered(const std::vector<const Region*>& unit, Frames delta) {
    std::vector<PieceSpan> spans;
    for (const Region* r : unit) spans.push_back({r->position + delta, r->end() + delta});
    std::sort(spans.begin(), spans.end(), [](const PieceSpan& x, const PieceSpan& y) { return x.a < y.a; });
    std::vector<PieceSpan> out;
    for (const PieceSpan& s : spans) {
        if (!out.empty() && s.a <= out.back().b) out.back().b = std::max(out.back().b, s.b);
        else out.push_back(s);
    }
    return out;
}

// True when one region of `p` reaches into two spans: clearing both from the
// same starting playlist would name it twice.
// The unit's own pieces are left out: on their own playlist (a copy along
// the row) they are what the copy lands next to, not a clip to clear twice.
bool straddles(const Playlist& p, const std::vector<PieceSpan>& spans,
               const std::vector<const Region*>& unit) {
    for (const Region& r : p.regions) {
        if (std::any_of(unit.begin(), unit.end(), [&r](const Region* m) { return m->id == r.id; })) {
            continue;
        }
        int hits = 0;
        for (const PieceSpan& s : spans) hits += (r.position < s.b && r.end() > s.a) ? 1 : 0;
        if (hits > 1) return true;
    }
    return false;
}

}  // namespace

void EditController::move_region_drag(double x, double y) {
    const int n = static_cast<int>(snapshot().edit->tracks.size());
    drag_.row_to = drop_row(view_, y, drag_.track, n);
    drag_.copy = drag_alt_ || free_values_;
    // Shift, or a drop on another row inside the dead zone, holds the time
    // exactly: a clip sent straight down never lands a few samples off.
    const bool hold = drag_shift_ ||
                      (drag_.off_row() && std::abs(x - drag_.press_x) < kClipDeadZonePx);
    Frames to = drag_.orig_start;
    if (!hold) to = snapped(drag_.orig_start + (view_.frame_at(x) - drag_.press_frame));
    drag_.start = to;
    drag_.end = to + (drag_.orig_end - drag_.orig_start);
    drag_.last_x = x;
    drag_.last_y = y;
}

bool EditController::release_region_drag(const Drag& d, std::string& why) {
    refresh_rows();
    const int n = static_cast<int>(snapshot().edit->tracks.size());
    const int rows = d.row_to < 0 ? 0 : visible_steps(view_, d.track, d.row_to);
    if (rows == 0 && !d.copy) {
        MoveRegion op;
        if (resolve_move(snapshot(), d.region, d.start, doc_.reserve_id(), op) &&
            !submit_place(op, why)) {
            return false;
        }
        select_region(d.region);
        return true;
    }
    if (rows == 0 && d.start == d.orig_start) return true;   // a copy dropped where it was
    const int dest = rows == 0 ? d.track : visible_row(view_, d.track, rows, n);
    if (dest < 0) {
        why = std::string("there is no visible track there. Nothing was ") +
              (d.copy ? "copied." : "moved.");
        return false;
    }
    return transfer_region(d.region, dest, d.start, d.copy, why);
}

bool EditController::transfer_region(Id region, int dest, Frames to, bool copy, std::string& why) {
    const char* gesture = copy ? "Copy Clip" : "Move Clip";
    const std::string nothing = copy ? ". Nothing was copied." : ". Nothing was moved.";
    if (mode_ == EditMode::Shuffle || mode_ == EditMode::Spot) {
        why = std::string("a clip goes to another track in Slip and Grid; ") +
              (mode_ == EditMode::Shuffle ? "Shuffle" : "Spot") + " does not allow it" + nothing;
        return false;
    }
    const TrackEdit* from = nullptr;
    const Region* r = find_region(snapshot(), region, &from);
    const TrackEdit* into = track(dest);
    if (r == nullptr || from == nullptr || into == nullptr) {
        why = "that clip or track is gone" + nothing;
        return false;
    }
    if (from->kind == TrackKind::Midi) {
        why = "a MIDI clip moves along its own track only" + nothing;
        return false;
    }
    if (into->kind == TrackKind::Midi) {
        why = into->name + " is a MIDI track and cannot take audio" + nothing;
        return false;
    }
    const Playlist* src = active(from);
    const Playlist* dst = active(into);
    if (dst == nullptr) {
        why = into->name + " has no playlist to take the clip" + nothing;
        return false;
    }
    if (!copy && src->freeze) {
        why = from->name + " is frozen; unfreeze it first" + nothing;
        return false;
    }
    if (dst->freeze) {
        why = into->name + " is frozen; unfreeze it first" + nothing;
        return false;
    }
    // No down-mix and no split: the material would change without a word.
    if (from->channels != into->channels) {
        why = "the clip is " + channels_name(from->channels) + " and " + into->name + " is " +
              channels_name(into->channels) + nothing;
        return false;
    }
    const std::vector<const Region*> unit = unit_regions(*src, *r);
    Frames first = r->position, last = r->end();
    for (const Region* m : unit) {
        first = std::min(first, m->position);
        last = std::max(last, m->end());
    }
    const Frames delta = std::max<Frames>(to, 0) - r->position;
    if (first + delta < 0) {
        why = "the clip would start before the session's start" + nothing;
        return false;
    }
    if (dst == src && delta == 0) return true;
    Clip clip;
    copy_range(snapshot(), *from, first, last, clip);
    const auto in_unit = [&unit](Id id) {
        return std::any_of(unit.begin(), unit.end(), [id](const Region* m) { return m->id == id; });
    };
    // A group's gap may hold another clip: only the unit's own pieces go.
    clip.regions.erase(std::remove_if(clip.regions.begin(), clip.regions.end(),
                                      [&](const Region& c) { return !in_unit(c.id); }),
                       clip.regions.end());
    clip.crossfades.erase(std::remove_if(clip.crossfades.begin(), clip.crossfades.end(),
                                         [&](const Crossfade& x) {
                                             return !in_unit(x.left) || !in_unit(x.right);
                                         }),
                          clip.crossfades.end());
    const std::vector<PieceSpan> spans = covered(unit, delta);
    if (straddles(*dst, spans, dst == src ? unit : std::vector<const Region*>{})) {
        why = "on " + into->name + " one clip reaches into two pieces of the group; move it in two "
              "steps" + nothing;
        return false;
    }
    std::vector<Member> members;
    const auto next = [this]() { return doc_.reserve_id(); };
    if (!copy) {
        for (const Region* m : unit) members.push_back(RemoveRegion{src->id, m->id});
    }
    for (const PieceSpan& s : spans) clear_range(*dst, s.a, s.b, next, members);
    const std::size_t mark = members.size();
    paste_clip(*dst, first + delta, clip, next, members, false);
    // paste_clip places the clip's regions in their order: the new ids, so
    // the group or loop is kept on the destination and the selection follows.
    std::vector<ClipGroupMember> group;
    Id picked = kNoId, leader = kNoId;
    std::size_t k = 0;
    for (std::size_t i = mark; i < members.size() && k < clip.regions.size(); ++i) {
        const auto* place = members[i].get_if<PlaceRegion>();
        if (place == nullptr) continue;
        const Region& orig = clip.regions[k++];
        if (orig.id == r->id) picked = place->region.id;
        if (orig.id == r->clip_group) leader = place->region.id;
        group.push_back(ClipGroupMember{place->region.id, orig.loop});
    }
    if (r->clip_group != 0 && group.size() > 1) {
        members.push_back(SetClipGroup{dst->id, leader != kNoId ? leader : group.front().region,
                                       std::move(group)});
    }
    if (!submit_compound(std::move(members), gesture, copy ? "copied" : "moved", why)) return false;
    if (picked != kNoId) select_region(picked);
    why.clear();
    return true;
}

}  // namespace sonora::ui
