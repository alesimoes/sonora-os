// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Trim and Grabber sub-modes' mouse (ADR-0376): Stretch and Loop trims,
// Separation and Object grabs. The ordinary press, move and release in
// edit_gestures.cpp hand a moded drag to these before their own switch.
#include <algorithm>
#include <cstdlib>

#include "edit_controller.h"
#include "edit_controller_detail.h"
#include "edit_loop_handle.h"
#include "automation_edit.h"
#include "sonora/api/elastic.h"
#if __has_include("sonora/ui_elastic/elastic_command.h")
#include "sonora/ui_elastic/elastic_command.h"
#define SONORA_STRETCH_TRIM 1
#endif

namespace sonora::ui {

using namespace model;
using namespace edit_detail;

namespace {

// The clips a Loop drag repeats and what already repeats them: the same
// reading loop_clip makes, so the drag and the command agree.
struct LoopSpan {
    Frames first = 0, last = 0;   // the loop's first clip(s)
    Frames end = 0;               // where its last repeat ends
    Id origin = kNoId;
    int repeats = 0;              // repeat clips
    // Whole laps after the first, as loop_clip's count.
    int laps() const {
        const Frames len = last - first;
        return repeats > 0 && len > 0 ? static_cast<int>((end - last + len / 2) / len) : 0;
    }
};

LoopSpan loop_span(const Playlist& p, const Region& r) {
    LoopSpan s{r.position, r.end(), r.end(), r.id, 0};
    if (r.clip_group == 0) return s;
    bool any = false;
    for (const Region& m : p.regions) {
        if (m.clip_group != r.clip_group) continue;
        s.end = std::max(s.end, m.end());
        if (m.loop != 0) {
            ++s.repeats;
            continue;
        }
        if (!any) {
            s.first = m.position;
            s.last = m.end();
            s.origin = m.id;
        }
        any = true;
        s.first = std::min(s.first, m.position);
        s.last = std::max(s.last, m.end());
    }
    return s;
}

// The clip and whatever moves with it: its group or loop, or itself alone.
std::vector<Id> unit_of(const Snapshot& snap, Id region) {
    const TrackEdit* t = nullptr;
    const Region* r = find_region(snap, region, &t);
    if (r == nullptr || r->clip_group == 0) return {region};
    std::vector<Id> out;
    for (const Region& m : active(t)->regions) {
        if (m.clip_group == r->clip_group) out.push_back(m.id);
    }
    return out;
}

std::string frozen_refusal(const TrackEdit& t) {
    return t.name + " is frozen; unfreeze it first. Nothing was moved.";
}

bool shuffle_or_spot(EditMode m) { return m == EditMode::Shuffle || m == EditMode::Spot; }

}  // namespace

bool EditController::next_tool_mode(std::string& why) {
    if (tool_ == Tool::Trim) {
        trim_mode_ = step_mode(trim_mode_);
    } else if (tool_ == Tool::Grab) {
        grab_mode_ = step_mode(grab_mode_);
    } else {
        why = std::string("the ") + tool_name(tool_) + " tool has no sub-modes; Trim and Grab do";
        return false;
    }
    forget_object_picks();
    return true;
}

// The drag every moded press starts: the clip under the pointer, selected, as
// the ordinary region drags leave it.
void EditController::begin_region_drag(const Hit& h, double x, double y, Drag::Kind kind,
                                       Drag::Mode mode) {
    const Region* r = find_region(snapshot(), h.region);
    drag_.kind = kind;
    drag_.mode = mode;
    drag_.track = drag_.track_end = h.track;
    drag_.press_x = x;
    drag_.press_y = y;
    drag_.press_frame = view_.frame_at(x);
    drag_.region = r->id;
    drag_.orig_start = drag_.start = r->position;
    drag_.orig_end = drag_.end = r->end();
    sel_.region = r->id;
    sel_.start = r->position;
    sel_.end = r->end();
    sel_.insertion = r->position;
}

bool EditController::press_tool_mode(const Hit& h, const Selection& before, double x, double y,
                                     std::string& why, bool& handled) {
    handled = false;
    const bool object = tool_ == Tool::Grab && grab_mode_ == GrabMode::Object;
    forget_object_picks();
    const bool in_region = h.region != kNoId;
    if (tool_ == Tool::Trim && trim_mode_ != TrimMode::Standard && in_region) {
        handled = true;
        if (trim_mode_ == TrimMode::Loop) {
            begin_region_drag(h, x, y, Drag::Kind::Loop, Drag::Mode::LoopTrim);
            return true;
        }
        // The stretch keeps the clip's start: the engine renders the new length
        // from it, so the left half has no meaning, and says so.
        const Region* r = find_region(snapshot(), h.region);
        if (view_.frame_at(x) - r->position < r->end() - view_.frame_at(x)) {
            why = "Stretch changes a clip's end: drag its right half. Nothing was stretched.";
            drag_ = Drag{};
            return false;
        }
        begin_region_drag(h, x, y, Drag::Kind::TrimEnd, Drag::Mode::Stretch);
        return true;
    }
    if (tool_ == Tool::Grab && grab_mode_ == GrabMode::Separation && in_region) {
        handled = true;
        const Frames at = view_.frame_at(x);
        // Inside the selection already on this clip's track: that range is the
        // piece, and the drag carries it.
        if (before.has_range() && before.autolane < 0 && before.covers(h.track) &&
            at >= before.start && at < before.end) {
            return press_carry(h, before, x, y, why);
        }
        begin_region_drag(h, x, y, Drag::Kind::Range, Drag::Mode::Separate);
        // A range, not the clip: separate() cuts at the range's ends.
        const Region* r = find_region(snapshot(), h.region);
        drag_.press_frame = std::clamp(snapped(drag_.press_frame), r->position, r->end());
        drag_.start = drag_.end = drag_.press_frame;
        sel_.region = kNoId;
        sel_.start = sel_.end = sel_.insertion = drag_.press_frame;
        return true;
    }
    if (!object) return true;
    if (!in_region) {
        if (!drag_shift_) sel_.objects.clear();
        return true;
    }
    handled = true;
    if (shuffle_or_spot(mode_)) {
        why = std::string("Object moves clips in Slip and Grid; ") +
              (mode_ == EditMode::Shuffle ? "Shuffle would have to ripple each track separately"
                                          : "Spot asks where a clip starts, one clip at a time") +
              ". Nothing was moved.";
        drag_ = Drag{};
        return false;
    }
    // A group or a loop is picked and dropped whole.
    const std::vector<Id> unit = unit_of(snapshot(), h.region);
    if (drag_shift_ && sel_.has_object(h.region)) {
        for (const Id id : unit) {
            sel_.objects.erase(std::remove(sel_.objects.begin(), sel_.objects.end(), id),
                               sel_.objects.end());
        }
        drag_ = Drag{};
        return true;
    }
    if (drag_shift_) {
        for (const Id id : unit) {
            if (!sel_.has_object(id)) sel_.objects.push_back(id);
        }
    } else if (!sel_.has_object(h.region)) {
        sel_.objects = unit;
    }
    begin_region_drag(h, x, y, Drag::Kind::Move, Drag::Mode::Object);
    return true;
}

bool EditController::press_carry(const Hit& h, const Selection& before, double x, double y,
                                 std::string& why) {
    const TrackEdit* t = nullptr;
    const Region* r = find_region(snapshot(), h.region, &t);
    const Frames a = std::max(before.start, r->position), b = std::min(before.end, r->end());
    const bool partial = a > r->position || b < r->end();
    std::string refusal;
    if (shuffle_or_spot(mode_)) {
        refusal = "Separation carries a piece in Slip and Grid only. Nothing was moved.";
    } else if (active(t)->freeze) {
        refusal = frozen_refusal(*t);
    } else if (partial && r->clip_group != 0) {
        refusal = "that clip is part of a group or a loop: ungroup or unloop it first, or drag "
                  "the whole of it. Nothing was moved.";
    }
    if (!refusal.empty()) {
        why = refusal;
        sel_ = before;
        drag_ = Drag{};
        return false;
    }
    begin_region_drag(h, x, y, Drag::Kind::Move, Drag::Mode::Separate);
    drag_.orig_start = drag_.start = a;
    drag_.orig_end = drag_.end = b;
    sel_ = before;   // the operator's range stays until the drop
    return true;
}

void EditController::move_tool_mode(double x) {
    const Region* r = find_region(snapshot(), drag_.region);
    if (r == nullptr) return;
    const Frames at = view_.frame_at(x);
    switch (drag_.mode) {
        case Drag::Mode::Stretch:
            // At least one frame, so the preview never inverts; the elastic
            // limits are checked at the drop, where the refusal can be held.
            drag_.end = std::max(snapped(drag_.orig_end + (at - drag_.press_frame)),
                                 drag_.orig_start + 1);
            break;
        case Drag::Mode::LoopTrim: {
            const TrackEdit* t = nullptr;
            find_region(snapshot(), r->id, &t);
            const LoopSpan s = loop_span(*active(t), *r);
            const Frames len = s.last - s.first, by = at - drag_.press_frame;
            // By the drag's direction: out adds laps from any grip; back takes
            // them away only when the loop was held by its end (the last half
            // lap), so a nudge or a grab elsewhere changes nothing.
            int want = s.laps();
            if (by > 0) {
                want += loop_handle_repeats(len, by);
            } else if (drag_.press_frame >= s.end - len / 2) {
                want = std::max(0, want - loop_handle_repeats(len, -by));
            }
            drag_.loops = want;
            drag_.end = s.last;   // the preview lays the laps after the first clip
            break;
        }
        case Drag::Mode::Separate: {
            if (drag_.kind == Drag::Kind::Move) {
                const Frames to =
                    std::max<Frames>(0, snapped(drag_.orig_start + (at - drag_.press_frame)));
                drag_.start = to;
                drag_.end = to + (drag_.orig_end - drag_.orig_start);
                break;
            }
            const Frames f = std::clamp(snapped(at), r->position, r->end());
            drag_.start = std::min(drag_.press_frame, f);
            drag_.end = std::max(drag_.press_frame, f);
            break;
        }
        case Drag::Mode::Object: {
            Frames delta = snapped(drag_.orig_start + (at - drag_.press_frame)) - drag_.orig_start;
            // The set stops at the session start rather than being refused.
            for (const Id id : sel_.objects) {
                if (const Region* o = find_region(snapshot(), id)) delta = std::max(delta, -o->position);
            }
            drag_.start = drag_.orig_start + delta;
            drag_.end = drag_.orig_end + delta;
            break;
        }
        case Drag::Mode::None: break;
    }
}

bool EditController::release_tool_mode(const Drag& d, std::string& why) {
    if (!d.moved) return true;
    switch (d.mode) {
        case Drag::Mode::Stretch: return release_stretch(d, why);
        case Drag::Mode::LoopTrim: return release_loop_trim(d, why);
        case Drag::Mode::Separate: return release_separation(d, why);
        case Drag::Mode::Object: return release_object(d, why);
        case Drag::Mode::None: break;
    }
    return true;
}

bool EditController::release_stretch(const Drag& d, std::string& why) {
    const Region* r = find_region(snapshot(), d.region);
    if (r == nullptr) return true;
    const Frames length = d.end - r->position;
    if (length == r->length) return true;
    const double ratio = static_cast<double>(length) / static_cast<double>(r->length);
    // The same limits ui/tce's TceDialog applies (ADR-0175): the controller is
    // below that module, so the words go to audio.elastic here, through the
    // one command path the Warp panel and the dialog share.
    if (!(ratio >= api::kMinElasticRatio) || ratio > api::kMaxElasticRatio) {
        why = "a stretch to " + api::elastic_detail::format_micro(ratio) + " times the length is outside " +
              api::elastic_detail::format_micro(api::kMinElasticRatio) + ".." +
              api::elastic_detail::format_micro(api::kMaxElasticRatio) +
              "; the clip keeps its length. Nothing was stretched.";
        return false;
    }
#ifdef SONORA_STRETCH_TRIM
    if (!stretch_sender_) {
        why = "Stretch needs the engine link, which is not connected. Nothing was stretched.";
        return false;
    }
    select_region(r->id);
    ElasticDeps deps;
    deps.send = stretch_sender_;
    deps.capabilities = stretch_caps_ ? stretch_caps_() : nullptr;
    return elastic_command(*this, deps, "elastic ratio " + api::elastic_detail::format_micro(ratio),
                           why);
#else
    why = "this build has no Elastic Audio; nothing was stretched";
    return false;
#endif
}

bool EditController::release_loop_trim(const Drag& d, std::string& why) {
    const TrackEdit* t = nullptr;
    const Region* r = find_region(snapshot(), d.region, &t);
    if (r == nullptr) return true;
    const LoopSpan s = loop_span(*active(t), *r);
    if (d.loops == s.laps()) return true;
    select_region(s.origin);
    // No laps left: the loop is taken away. One undo step either way.
    return d.loops >= 1 ? loop_clip(d.loops, why) : unloop_clip(why);
}

bool EditController::release_carry(const Drag& d, std::string& why) {
    const TrackEdit* t = nullptr;
    const Region* r = find_region(snapshot(), d.region, &t);
    if (r == nullptr) return true;
    const Frames a = d.orig_start, b = d.orig_end, delta = d.start - d.orig_start;
    const Id keep = r->id;
    if (a <= r->position && b >= r->end()) {   // the whole clip: a plain move
        MoveRegion op;
        if (!resolve_move(snapshot(), keep, r->position + delta, doc_.reserve_id(), op)) return true;
        if (!submit_place(op, why)) return false;
        select_region(keep);
        return true;
    }
    const Id playlist = t->active_playlist;
    std::vector<Member> members;
    Id piece = keep;
    // Right cut first, so the left part keeps the clip's id, as separate() does.
    if (b < r->end()) members.push_back(SplitRegion{playlist, keep, b, doc_.reserve_id()});
    if (a > r->position) {
        piece = doc_.reserve_id();
        members.push_back(SplitRegion{playlist, keep, a, piece});
    }
    std::vector<std::string> left_all;
    if (delta != 0) {
        const Frames to = a + delta, end = b + delta;
        const auto around = [to, end](Frames s, Frames e) { return s < to && e > end; };
        MoveRegion op{playlist, piece, to, kNoId};
        // Landing inside a clip, the parts left behind included, splits it.
        bool split = (a > r->position && around(r->position, a)) ||
                     (b < r->end() && around(b, r->end()));
        for (const Region& o : active(t)->regions) {
            if (o.id != keep && around(o.position, o.end())) split = true;
        }
        if (split) op.split_right_id = doc_.reserve_id();
        members.push_back(op);
        if (automation_follows_edit_) {
            std::vector<const AutomationLane*> left;
            for (EditAutomation& f : follow_move_ops(*t, a, b, to, &left)) {
                members.push_back(std::move(f));
            }
            left_all = lane_labels(*t, left);
        }
    }
    // Cut and carry are one Compound, so one undo step.
    if (!submit_compound(std::move(members), "Separate", "separated", why)) return false;
    note_left_behind("Move", left_all);
    select_region(piece);
    return true;
}

bool EditController::release_separation(const Drag& d, std::string& why) {
    if (d.kind == Drag::Kind::Move) return release_carry(d, why);
    const Region* r = find_region(snapshot(), d.region);
    if (r == nullptr || d.end <= d.start) return true;
    if (d.start <= r->position && d.end >= r->end()) {
        why = "the range covers the whole clip, so there is nothing to separate. Nothing was cut.";
        return false;
    }
    select_span(d.track, 1, d.start, d.end);
    if (!separate(why)) return false;
    // The piece that was dragged over stays selected: the Grabber's Time mode
    // then moves it.
    if (const Region* piece = region_at(d.track, d.start)) select_region(piece->id);
    return true;
}

bool EditController::release_object(const Drag& d, std::string& why) {
    const Frames delta = d.start - d.orig_start;
    if (delta == 0) return true;
    struct Pick {
        const TrackEdit* track;
        const Region* region;
    };
    std::vector<Id> ids;
    for (const Id id : sel_.objects) {
        for (const Id member : unit_of(snapshot(), id)) {
            if (std::find(ids.begin(), ids.end(), member) == ids.end()) ids.push_back(member);
        }
    }
    std::vector<Pick> picked;
    for (const Id id : ids) {
        const TrackEdit* t = nullptr;
        const Region* r = find_region(snapshot(), id, &t);
        if (r == nullptr) continue;
        if (active(t)->freeze) {   // one frozen clip refuses the whole gesture
            why = frozen_refusal(*t);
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
    std::vector<std::string> left_all;
    for (const Pick& p : picked) {
        const Frames to = p.region->position + delta;
        MoveRegion op{p.track->active_playlist, p.region->id, to, kNoId};
        // Landing inside a clip that is not moving splits it.
        for (const Region& o : active(p.track)->regions) {
            if (std::find(ids.begin(), ids.end(), o.id) == ids.end() && o.position < to &&
                o.end() > to + p.region->length) {
                op.split_right_id = doc_.reserve_id();
            }
        }
        members.push_back(op);
        if (!automation_follows_edit_) continue;
        std::vector<const AutomationLane*> left;
        for (EditAutomation& f :
             follow_move_ops(*p.track, p.region->position, p.region->end(), to, &left)) {
            members.push_back(std::move(f));
        }
        for (std::string& n : lane_labels(*p.track, left)) left_all.push_back(std::move(n));
    }
    if (members.empty()) return true;
    // One Compound: anything the model refuses refuses the whole gesture.
    if (!submit_compound(std::move(members), "Move Objects", "moved", why)) return false;
    note_left_behind("Move", left_all);
    return true;
}

}  // namespace sonora::ui
