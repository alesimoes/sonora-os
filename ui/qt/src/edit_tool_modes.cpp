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
    Frames first = 0, last = 0;
    Id origin = kNoId;
    int repeats = 0;
};

LoopSpan loop_span(const Playlist& p, const Region& r) {
    LoopSpan s{r.position, r.end(), r.id, 0};
    if (r.clip_group == 0) return s;
    bool any = false;
    for (const Region& m : p.regions) {
        if (m.clip_group != r.clip_group) continue;
        if (m.loop != 0) {
            ++s.repeats;
            continue;
        }
        if (!any) s = LoopSpan{m.position, m.end(), m.id, s.repeats};
        any = true;
        s.first = std::min(s.first, m.position);
        s.last = std::max(s.last, m.end());
    }
    return s;
}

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

bool EditController::press_tool_mode(const Hit& h, double x, double y, std::string& why,
                                     bool& handled) {
    handled = false;
    const bool object = tool_ == Tool::Grab && grab_mode_ == GrabMode::Object;
    if (!object) sel_.objects.clear();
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
    if (mode_ == EditMode::Shuffle || mode_ == EditMode::Spot) {
        why = std::string("Object moves clips in Slip and Grid; ") +
              (mode_ == EditMode::Shuffle ? "Shuffle would have to ripple each track separately"
                                          : "Spot asks where a clip starts, one clip at a time") +
              ". Nothing was moved.";
        drag_ = Drag{};
        return false;
    }
    if (drag_shift_ && sel_.has_object(h.region)) {
        sel_.objects.erase(std::remove(sel_.objects.begin(), sel_.objects.end(), h.region),
                           sel_.objects.end());
        drag_ = Drag{};
        return true;
    }
    if (drag_shift_) {
        sel_.objects.push_back(h.region);
    } else if (!sel_.has_object(h.region)) {
        sel_.objects = {h.region};
    }
    begin_region_drag(h, x, y, Drag::Kind::Move, Drag::Mode::Object);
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
            drag_.loops = loop_handle_repeats(s.last - s.first, at - s.last);
            break;
        }
        case Drag::Mode::Separate: {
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
    select_region(s.origin);
    if (d.loops >= 1) return loop_clip(d.loops, why);
    // Dragged back inside the first clip: the loop is taken away. One undo step.
    return s.repeats > 0 ? unloop_clip(why) : true;
}

bool EditController::release_separation(const Drag& d, std::string& why) {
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
    std::vector<Pick> picked;
    for (const Id id : sel_.objects) {
        const TrackEdit* t = nullptr;
        if (const Region* r = find_region(snapshot(), id, &t)) picked.push_back({t, r});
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
        MoveRegion op;
        if (!resolve_move(snapshot(), p.region->id, p.region->position + delta, doc_.reserve_id(), op)) {
            continue;
        }
        members.push_back(op);
        if (!automation_follows_edit_) continue;
        std::vector<const AutomationLane*> left;
        for (EditAutomation& f : follow_move_ops(*p.track, p.region->position, p.region->end(),
                                                 op.position, &left)) {
            members.push_back(std::move(f));
        }
        for (std::string& n : lane_labels(*p.track, left)) left_all.push_back(std::move(n));
    }
    if (members.empty()) return true;
    // One Compound: a clip the model refuses (a locked or frozen track) refuses
    // the whole gesture, and nothing moves.
    if (!submit_compound(std::move(members), "Move Objects", "moved", why)) return false;
    note_left_behind("Move", left_all);
    return true;
}

}  // namespace sonora::ui
