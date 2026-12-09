// SPDX-License-Identifier: GPL-3.0-or-later
// The Automation Dip contract (ADR-0363 section 1): every malformed request
// is refused with a reason and an empty Compound, never a partial plan.
#include <cmath>

#include "model_test.h"
#include "sonora/model/automation_dip.h"

namespace {

using namespace sonora::model;
using namespace model_test;

DipRequest valid_request() {
    DipRequest r;
    r.tracks = {1, 2};
    r.from = 48000;
    r.to = 96000;
    r.db = -4.0f;
    r.ramp_in = 2400;
    r.ramp_out = 2400;
    return r;
}

bool refused(const DipRequest& r) {
    const DipPlan plan = plan_automation_dip(Snapshot{}, r);
    return !plan.refusal.empty() && plan.compound.ops.empty() && !dip_request_refusal(r).empty();
}

int refuses_malformed_requests() {
    CHECK(dip_request_refusal(valid_request()).empty());

    DipRequest r = valid_request();
    r.tracks.clear();
    CHECK(refused(r));

    r = valid_request();
    r.to = r.from;
    CHECK(refused(r));
    r.to = r.from - 1;
    CHECK(refused(r));

    r = valid_request();
    r.db = kMaxDipDb + 1.0f;
    CHECK(refused(r));
    r.db = -kMaxDipDb - 1.0f;
    CHECK(refused(r));

    r = valid_request();
    r.ramp_in = -1;
    CHECK(refused(r));

    r = valid_request();
    r.param = AutomationParam::Pan;
    CHECK(refused(r));
    r.param = AutomationParam::VolumeTrim;
    CHECK(dip_request_refusal(r).empty());
    return 0;
}

int a_refused_plan_carries_no_members() {
    const DipPlan plan = plan_automation_dip(Snapshot{}, valid_request());
    CHECK(!plan.refusal.empty());  // no such track in an empty session
    CHECK(plan.compound.ops.empty());
    return 0;
}

struct Rig {
    History h{new_session(settings())};
    std::vector<Id> tracks;
    explicit Rig(int n) {
        Ids ids(h.current());
        for (int i = 0; i < n; ++i) {
            const AddTrack t = add_track(ids, "T" + std::to_string(i));
            std::string e;
            h.apply(t, e);
            tracks.push_back(t.track);
        }
    }
    void lane(Id track, AutomationParam p, std::vector<AutomationPoint> pts) {
        std::string e;
        h.apply(EditAutomation{track, p, 0, kMaxInteger, std::move(pts)}, e);
    }
    const AutomationLane* get(std::size_t i, AutomationParam p = AutomationParam::Volume) const {
        return h.current().edit->tracks[i]->lane(p);
    }
};

DipRequest request_for(const Rig& r, Frames from, Frames to, float db, Frames in, Frames out) {
    DipRequest q;
    q.tracks = r.tracks;
    q.from = from;
    q.to = to;
    q.db = db;
    q.ramp_in = in;
    q.ramp_out = out;
    return q;
}

double value_at(const AutomationLane& l, Frames t) {
    const auto& p = l.points;
    if (t <= p.front().at) return p.front().value;
    for (std::size_t i = 1; i < p.size(); ++i) {
        if (t <= p[i].at && p[i].at > p[i - 1].at) {
            const double f = double(t - p[i - 1].at) / double(p[i].at - p[i - 1].at);
            return p[i - 1].value + f * (p[i].value - p[i - 1].value);
        }
    }
    return p.back().value;
}

bool near(double a, double b) { return std::fabs(a - b) < 1e-4; }

int seeds_from_the_fader_without_a_lane() {
    Rig r(1);
    std::string e;
    CHECK(r.h.apply(SetMix{[&] {
        TrackMix m = *r.h.current().mix.find(r.tracks[0]);
        m.gain_db = -3.0f;
        return m;
    }()}, e));
    const DipPlan plan = plan_automation_dip(r.h.current(), request_for(r, 1000, 5000, -6.0f, 1000, 1000));
    CHECK(plan.refusal.empty());
    CHECK_APPLY(r.h, Operation(plan.compound));
    const AutomationLane* l = r.get(0);
    CHECK(l != nullptr);
    CHECK(near(value_at(*l, 0), -3.0));
    CHECK(near(value_at(*l, 1000), -3.0));
    CHECK(near(value_at(*l, 2000), -9.0));
    CHECK(near(value_at(*l, 4000), -9.0));
    CHECK(near(value_at(*l, 5000), -3.0));
    CHECK(near(value_at(*l, 9000), -3.0));
    CHECK(near(value_at(*l, 1500), -6.0));
    return 0;
}

int keeps_existing_rides_and_leaves_outside_alone() {
    Rig r(1);
    r.lane(r.tracks[0], AutomationParam::Volume, {{0, 0.0f}, {3000, -10.0f}, {8000, -2.0f}});
    const AutomationLane before = *r.get(0);
    const DipPlan plan = plan_automation_dip(r.h.current(), request_for(r, 2000, 6000, -4.0f, 500, 500));
    CHECK(plan.refusal.empty() && plan.compound.ops.size() == 1);
    CHECK_APPLY(r.h, Operation(plan.compound));
    const AutomationLane& l = *r.get(0);
    for (Frames t : {0, 500, 1999, 6001, 7000, 8000, 9000}) {
        CHECK(near(value_at(l, t), value_at(before, t)));
    }
    // Plateau: the old ride minus 4 dB, exactly, including its own breakpoint.
    for (Frames t : {2500, 3000, 4000, 5500}) {
        CHECK(near(value_at(l, t), value_at(before, t) - 4.0));
    }
    // The ends are the old curve; the ramp midpoint is half the dip.
    CHECK(near(value_at(l, 2000), value_at(before, 2000)));
    CHECK(near(value_at(l, 2250), value_at(before, 2250) - 2.0));
    CHECK(r.get(0)->points.size() <= kMaxAutomationPoints);
    CHECK(invariants_hold(r.h.current()));
    return 0;
}

int ramps_longer_than_the_range_shrink_in_proportion() {
    Rig r(1);
    r.lane(r.tracks[0], AutomationParam::Volume, {{0, 0.0f}});
    const DipPlan plan = plan_automation_dip(r.h.current(), request_for(r, 1000, 3000, -8.0f, 6000, 2000));
    CHECK(plan.refusal.empty());
    CHECK_APPLY(r.h, Operation(plan.compound));
    const AutomationLane& l = *r.get(0);
    // 3:1 over 2000 frames: the peak is at 1000 + 1500.
    CHECK(near(value_at(l, 2500), -8.0));
    CHECK(near(value_at(l, 1000), 0.0));
    CHECK(near(value_at(l, 3000), 0.0));
    CHECK(near(value_at(l, 1750), -4.0));
    return 0;
}

int zero_ramps_write_steps_at_the_edges() {
    Rig r(1);
    r.lane(r.tracks[0], AutomationParam::Volume, {{0, -1.0f}});
    const DipPlan plan = plan_automation_dip(r.h.current(), request_for(r, 1000, 3000, -5.0f, 0, 0));
    CHECK(plan.refusal.empty());
    CHECK_APPLY(r.h, Operation(plan.compound));
    const AutomationLane& l = *r.get(0);
    CHECK(near(value_at(l, 999), -1.0));
    CHECK(near(value_at(l, 1001), -6.0));
    CHECK(near(value_at(l, 2999), -6.0));
    CHECK(near(value_at(l, 3001), -1.0));
    CHECK(invariants_hold(r.h.current()));
    return 0;
}

int clamps_at_the_lane_floor_and_reports() {
    Rig r(2);
    r.lane(r.tracks[0], AutomationParam::Volume, {{0, -140.0f}});
    const DipPlan plan = plan_automation_dip(r.h.current(), request_for(r, 1000, 3000, -20.0f, 0, 0));
    CHECK(plan.refusal.empty());
    CHECK(plan.clamped.size() == 1 && plan.clamped[0] == r.tracks[0]);
    CHECK_APPLY(r.h, Operation(plan.compound));
    CHECK(near(value_at(*r.get(0), 2000), kMinGainDb));
    return 0;
}

int writes_the_trim_lane_from_zero() {
    Rig r(1);
    DipRequest q = request_for(r, 1000, 3000, 3.0f, 0, 0);
    q.param = AutomationParam::VolumeTrim;
    const DipPlan plan = plan_automation_dip(r.h.current(), q);
    CHECK(plan.refusal.empty());
    CHECK_APPLY(r.h, Operation(plan.compound));
    CHECK(r.get(0) == nullptr);
    const AutomationLane* l = r.get(0, AutomationParam::VolumeTrim);
    CHECK(l != nullptr && near(value_at(*l, 2000), 3.0) && near(value_at(*l, 0), 0.0));
    return 0;
}

int six_tracks_are_one_compound_and_one_undo() {
    Rig r(6);
    for (const Id t : r.tracks) r.lane(t, AutomationParam::Volume, {{0, 0.0f}, {5000, -2.0f}});
    const Snapshot before = r.h.current();
    const DipPlan plan = plan_automation_dip(before, request_for(r, 1000, 3000, -4.0f, 100, 100));
    CHECK(plan.refusal.empty() && plan.compound.ops.size() == 6);
    CHECK(plan.compound.label == "Automation Dip");
    CHECK_APPLY(r.h, Operation(plan.compound));
    CHECK(!(r.h.current() == before));
    CHECK(r.h.undo());
    CHECK(r.h.current().edit->tracks == before.edit->tracks);
    return 0;
}

int off_mode_tracks_are_reported_and_mode_kept() {
    Rig r(2);
    std::string e;
    TrackMix m = *r.h.current().mix.find(r.tracks[1]);
    m.automation = AutomationMode::Off;
    CHECK(r.h.apply(SetMix{m}, e));
    const DipPlan plan = plan_automation_dip(r.h.current(), request_for(r, 1000, 3000, -4.0f, 0, 0));
    CHECK(plan.refusal.empty());
    CHECK(plan.off_mode.size() == 1 && plan.off_mode[0] == r.tracks[1]);
    return 0;
}

int refuses_whole_when_too_many_tracks_or_unknown_track() {
    Rig r(2);
    DipRequest q = request_for(r, 1000, 3000, -4.0f, 0, 0);
    q.tracks.assign(kMaxCompoundMembers + 1, r.tracks[0]);
    DipPlan plan = plan_automation_dip(r.h.current(), q);
    CHECK(!plan.refusal.empty() && plan.compound.ops.empty());
    q = request_for(r, 1000, 3000, -4.0f, 0, 0);
    q.tracks.push_back(9999);
    plan = plan_automation_dip(r.h.current(), q);
    CHECK(!plan.refusal.empty() && plan.compound.ops.empty());
    return 0;
}

}  // namespace

int main() {
    if (refuses_malformed_requests() != 0) return 1;
    if (a_refused_plan_carries_no_members() != 0) return 1;
    if (seeds_from_the_fader_without_a_lane() != 0) return 1;
    if (keeps_existing_rides_and_leaves_outside_alone() != 0) return 1;
    if (ramps_longer_than_the_range_shrink_in_proportion() != 0) return 1;
    if (zero_ramps_write_steps_at_the_edges() != 0) return 1;
    if (clamps_at_the_lane_floor_and_reports() != 0) return 1;
    if (writes_the_trim_lane_from_zero() != 0) return 1;
    if (six_tracks_are_one_compound_and_one_undo() != 0) return 1;
    if (off_mode_tracks_are_reported_and_mode_kept() != 0) return 1;
    if (refuses_whole_when_too_many_tracks_or_unknown_track() != 0) return 1;
    std::printf("test_automation_dip: ok\n");
    return 0;
}
