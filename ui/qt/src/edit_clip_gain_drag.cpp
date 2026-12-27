// SPDX-License-Identifier: GPL-3.0-or-later
//
// The clip gain line in the hand (ADR-0387 section 6), with the Smart Tool or
// the Grabber: up or down changes the level of the clip, of every picked clip,
// or of the selected range alone; one undo step a drag. The line crosses the
// zones of the other gestures, so a press on it waits for the direction: a
// click or a sideways drag is what it would have been without the line.
#include <algorithm>
#include <cmath>
#include <utility>

#include "clip_gain_geometry.h"
#include "edit_controller.h"
#include "edit_controller_detail.h"
#include "range_targets.h"

namespace sonora::ui {

using namespace model;
using namespace edit_detail;

bool EditController::press_gain_line(const Hit& h, const Selection& before, double x, double y) {
    if (!view_.gain_lines || gain_line_passed_ || h.region == kNoId) return false;
    if (drag_shift_ || free_values_ || sub_mode_active()) return false;   // those pick, or are a mode's
    if (tool_ != Tool::Smart && tool_ != Tool::Grab) return false;
    if (h.zone != HitZone::Select && h.zone != HitZone::Body) return false;
    if (mode_ == EditMode::Spot && (tool_ == Tool::Grab || h.zone == HitZone::Body)) return false;
    const Region* r = find_region(snapshot(), h.region);
    const Playlist* p = active(track(h.track));
    if (r == nullptr || r->mute || p == nullptr || p->freeze) return false;
    const ClipGainArea area = clip_gain_area(view_.y_of_track(h.track), view_.row_h(h.track));
    const Frames at = view_.frame_at(x);
    if (!area.grips() ||
        std::abs(y - area.y_of(r->gain_db + clip_line_db_at(*r, at))) > kGainGripPx) {
        return false;
    }
    sel_ = before;
    drag_.kind = Drag::Kind::ClipGain;
    drag_.track = drag_.track_end = h.track;
    drag_.region = r->id;
    drag_.press_x = x;
    drag_.press_y = y;
    drag_.press_frame = at;
    drag_.orig_start = drag_.start = r->position;
    drag_.orig_end = drag_.end = r->end();
    if (before.region == kNoId && before.has_range() && before.autolane < 0 && at >= before.start &&
        at < before.end) {
        const std::vector<int> rows =
            range_targets(before, static_cast<int>(snapshot().edit->tracks.size()));
        drag_.range = std::find(rows.begin(), rows.end(), h.track) != rows.end();
    }
    return true;
}

std::vector<Id> EditController::gain_drag_clips(const Drag& d) const {
    std::vector<Id> ids = live_picks(sel_);
    if (std::find(ids.begin(), ids.end(), d.region) == ids.end()) ids = linked_regions(d.region);
    return ids;
}

void EditController::move_clip_gain(double x, double y) {
    if (!drag_.moved) {
        if (std::abs(y - drag_.press_y) >= kDragSlopPx) {
            drag_.moved = true;
            const std::vector<Id> held = live_picks(sel_);
            const bool picked = std::find(held.begin(), held.end(), drag_.region) != held.end();
            if (!drag_.range && !(picked && held.size() > 1)) select_region(drag_.region);
        } else if (std::abs(x - drag_.press_x) >= kDragSlopPx) {
            const Drag was = drag_;
            std::string ignored;   // nothing in these zones refuses a press
            gain_line_passed_ = true;
            press(was.press_x, was.press_y, ignored);
            gain_line_passed_ = false;
            move(x, y);
            return;
        } else {
            return;
        }
    }
    const Region* r = find_region(snapshot(), drag_.region);
    if (r == nullptr) return;
    const ClipGainArea area = clip_gain_area(view_.y_of_track(drag_.track), view_.row_h(drag_.track));
    const double fine = free_values_ ? 0.1 : 1.0;
    const double want = r->gain_db + (drag_.press_y - y) * area.db_per_px() * fine;
    // Whole tenths, the resolution the line says its value in.
    const double level = std::clamp(std::round(want * 10.0) / 10.0,
                                    static_cast<double>(kMinGainDb), static_cast<double>(kMaxGainDb));
    drag_.gain_db = static_cast<float>(level - static_cast<double>(r->gain_db));
}

bool EditController::release_clip_gain(const Drag& d, std::string& why) {
    if (!d.moved) {
        gain_line_passed_ = true;
        const bool pressed = press(d.press_x, d.press_y, why);
        gain_line_passed_ = false;
        return pressed && release(d.press_x, d.press_y, why);
    }
    if (d.gain_db == 0.0f) return true;
    if (d.range) return range_clip_gain(d.gain_db, false, why);
    std::vector<Member> members;
    for (const Id id : gain_drag_clips(d)) {
        const TrackEdit* t = nullptr;
        const Region* r = find_region(snapshot(), id, &t);
        if (r == nullptr) continue;
        const float to = std::clamp(r->gain_db + d.gain_db, kMinGainDb, kMaxGainDb);
        if (to != r->gain_db) {
            members.push_back(SetRegionGain{t->active_playlist, r->id, to, r->gain_line});
        }
    }
    if (members.empty()) return true;
    if (members.size() == 1) return submit(*members.front().get_if<SetRegionGain>(), why);
    return submit_compound(std::move(members), "Clip Gain", "changed", why);
}

}  // namespace sonora::ui
