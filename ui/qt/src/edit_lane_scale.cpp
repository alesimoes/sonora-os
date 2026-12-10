// SPDX-License-Identifier: GPL-3.0-or-later
//
// The vertical scale of the automation lanes (ADR-0364): which window of
// values each lane shows, seeded when a lane first appears and changed by the
// scale commands and the wheel. Interface state only: no EditAutomation, no
// session field, nothing sent to the engine.
#include <algorithm>
#include <cmath>
#include <iterator>

#include "edit_controller.h"

namespace sonora::ui {

using namespace model;

namespace {

// The static value a lane with no breakpoints plays (a trim plays 0 dB).
float static_value(const Snapshot& s, Id track, AutomationParam p) {
    const TrackMix* mix = s.mix.find(track);
    if (mix == nullptr || p == AutomationParam::VolumeTrim) return 0.0f;
    return p == AutomationParam::Volume ? mix->gain_db : mix->pan;
}

}  // namespace

// Windows of tracks that are gone are dropped, so the map does not grow and an
// id reused never inherits one. Only when the document moved: it is a scan of
// the map against the tracks.
void EditController::prune_lane_scales() const {
    const Snapshot& s = doc_.snapshot();
    if (view_.lane_scales.empty() || s.revision == lane_scales_revision_) return;
    lane_scales_revision_ = s.revision;
    for (auto it = view_.lane_scales.begin(); it != view_.lane_scales.end();) {
        const Id id = it->first.first;
        const bool alive = std::any_of(s.edit->tracks.begin(), s.edit->tracks.end(),
                                       [id](const auto& t) { return t->id == id; });
        it = alive ? std::next(it) : view_.lane_scales.erase(it);
    }
}

void EditController::seed_lane_scales() const {
    const auto& ts = doc_.snapshot().edit->tracks;
    for (std::size_t i = 0; i < ts.size() && i < view_.open.size(); ++i) {
        if (view_.open[i] == 0) continue;
        const TrackEdit& t = *ts[i];
        for (int l = 0; l < kLaneCount; ++l) {
            const std::pair<Id, int> key{t.id, l};
            if (view_.lane_scales.count(key) != 0) continue;
            const AutomationParam p = lane_param(l);
            const float value = lane_value_at(t.lane(p), sel_.insertion,
                                              static_value(doc_.snapshot(), t.id, p));
            LaneScale s = LaneScale::opened(p, value);
            if (default_lane_span_ == LaneSpan::Full && p != AutomationParam::Pan) {
                s.span = LaneSpan::Full;
            }
            view_.lane_scales[key] = s;
        }
    }
}

LaneScale EditController::lane_scale(int index, int lane) const {
    const TrackEdit* t = track(index);
    if (t == nullptr || lane < 0 || lane >= kLaneCount) return LaneScale::opened(lane_param(0), 0.0f);
    refresh_rows();
    return view_.lane_scale(t->id, lane);
}

float EditController::autolane_value_at(int index, int lane, double y) const {
    return lane_scale(index, lane).value(view_.autolane_position(index, lane, y));
}

bool EditController::lane_target(int& index, int& lane) const {
    index = sel_.track;
    lane = sel_.autolane >= 0 ? sel_.autolane : event_lane_;
    return track(index) != nullptr && autolanes_shown(index) && lane >= 0 && lane < kLaneCount;
}

bool EditController::change_lane_scale(int index, int lane, const LaneScale& to) {
    const TrackEdit* t = track(index);
    if (t == nullptr) return false;
    view_.lane_scales[{t->id, lane}] = to;
    return true;
}

bool EditController::set_lane_span(int index, int lane, LaneSpan span, std::string& why) {
    const TrackEdit* t = track(index);
    if (t == nullptr || lane < 0 || lane >= kLaneCount) {
        why = "that lane does not exist";
        return false;
    }
    const AutomationParam p = lane_param(lane);
    LaneScale s = lane_scale(index, lane);
    if (span == LaneSpan::Fit) {
        std::vector<float> values;
        if (const AutomationLane* l = t->lane(p)) {
            for (const AutomationPoint& q : l->points) values.push_back(q.value);
        }
        if (values.empty()) values.push_back(static_value(snapshot(), t->id, p));
        s = fit_lane_scale(p, values);
    } else {
        s.span = span;
        if (span == LaneSpan::Pan100) s.centre = 0.0f;
    }
    return change_lane_scale(index, lane, s);
}

bool EditController::zoom_lane(int direction, std::string& why) {
    int index = 0, lane = 0;
    if (!lane_target(index, lane)) {
        why = "open an automation lane and select it to change its scale";
        return false;
    }
    const LaneScale s = lane_scale(index, lane);
    return change_lane_scale(index, lane, direction > 0 ? s.zoomed_in() : s.zoomed_out());
}

bool EditController::fit_lane(std::string& why) {
    int index = 0, lane = 0;
    if (!lane_target(index, lane)) {
        why = "open an automation lane and select it to change its scale";
        return false;
    }
    return set_lane_span(index, lane, LaneSpan::Fit, why);
}

bool EditController::lane_wheel(double x, double y, double dx, double dy, bool alt, bool shift) {
    if (!alt && !shift) return false;
    const Hit h = hit(x, y);
    if (h.track < 0 || h.zone != HitZone::Automation || h.autolane < 0) return false;
    // With Alt down some platforms report the wheel as horizontal.
    const double d = dy != 0.0 ? dy : dx;
    if (d == 0.0) return true;  // over a lane, nothing to do: do not scroll the view
    const LaneScale s = lane_scale(h.track, h.autolane);
    // A window that cannot scroll (Full, whole-range Pan) leaves Shift+wheel to
    // the timeline, which scrolls time with it.
    if (!alt && s.is_full()) return false;
    if (alt) return change_lane_scale(h.track, h.autolane, d > 0 ? s.zoomed_in() : s.zoomed_out());
    return change_lane_scale(h.track, h.autolane, s.scrolled(d > 0 ? 1 : -1));
}

}  // namespace sonora::ui
