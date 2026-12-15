// SPDX-License-Identifier: GPL-3.0-or-later
//
// The plan builder's strip and send lanes (ADR-0027 §10): a strip table of
// max_buses + 1 rows, the Master last, keyed by the strip; a bus's Volume,
// Pan and Mute, the Master's Volume, a send's level and pan and a track's
// mute copied into auto_points; a lane with a NaN, or a mute lane holding
// anything but 0 or 1, left out with the rest still played.
#include <cmath>
#include <cstdio>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "sonora/model/history.h"
#include "sonora/model/operations.h"
#include "sonora/plan_builder.h"
#include "sonora/playback_plan.h"

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
            return 1;                                                                  \
        }                                                                              \
    } while (0)

namespace {

using namespace sonora::model;
using sonora::PlaybackPlan;

constexpr Id kVox = 100;
constexpr Id kBus = 200;
constexpr Id kSend = 300;

sonora::BuildLimits limits() {
    sonora::BuildLimits l;
    l.engine_tracks = 2;
    l.max_segments = 64;
    l.max_chunk_slots = 1024;
    l.chunk_frames = 256;
    l.window_frames = 1024;
    l.pool_chunks = 128;
    l.max_delay_frames = 4096;
    l.delay_lines = 8;
    l.max_buses = 3;
    return l;
}

const sonora::SourceSlot kNoSources = [](const Source&, uint32_t&, std::string& e) {
    e = "no source expected";
    return sonora::SlotOutcome::Refused;
};

EditAutomation lane(Id strip, AutomationParam p, std::vector<AutomationPoint> points, Id send = 0) {
    EditAutomation e;
    e.track = strip;
    e.param = p;
    e.from = 0;
    e.to = kMaxInteger;
    e.points = std::move(points);
    e.send = send;
    return e;
}

bool session(History& h, std::string& error) {
    AddTrack t;
    t.track = kVox;
    t.playlist = kVox + 1;
    t.name = "Vox";
    t.playlist_name = "Vox.01";
    t.mix.input.push_back(0);
    AddSend send;
    send.strip = kVox;
    send.send = kSend;
    send.slot = 2;
    send.bus = kBus;
    const std::vector<AutomationPoint> dip = {{0, 0.0f}, {96000, -12.0f}};
    const bool ok =
        h.apply(t, error) && h.apply(AddBus{kBus, "Drums Aux", BusMix{}}, error) &&
        h.apply(send, error) && h.apply(lane(kBus, AutomationParam::Volume, dip), error) &&
        h.apply(lane(kBus, AutomationParam::Pan, {{0, -0.5f}}), error) &&
        h.apply(lane(kBus, AutomationParam::Mute, {{0, 0.0f}, {48000, 0.0f}, {48000, 1.0f}}),
                error) &&
        h.apply(lane(kMasterOutput, AutomationParam::Volume, {{0, -3.0f}}), error) &&
        h.apply(lane(kVox, AutomationParam::Mute, {{0, 1.0f}}), error) &&
        h.apply(lane(kVox, AutomationParam::SendLevel, {{0, -6.0f}, {1000, -20.0f}}, kSend),
                error) &&
        h.apply(lane(kVox, AutomationParam::SendPan, {{0, 0.25f}}, kSend), error);
    if (!ok) std::fprintf(stderr, "session refused: %s\n", error.c_str());
    return ok;
}

bool build(const Snapshot& s, PlaybackPlan*& plan, std::string& error) {
    sonora::PlanReport report;
    return sonora::build_plan(s, limits(), kNoSources, 1, plan, report, error);
}

float point(const PlaybackPlan& p, uint32_t first, uint32_t i) { return p.auto_points[first + i].value; }

int test_strip_and_send_lanes_are_copied() {
    History h(new_session(SessionSettings{}));
    std::string error;
    CHECK(session(h, error));
    PlaybackPlan* plan = nullptr;
    CHECK(build(h.current(), plan, error));
    CHECK(plan->strip_count == limits().max_buses + 1);
    const sonora::PlanStrip& bus = plan->strips[0];
    CHECK(bus.key == kBus);
    CHECK(bus.count[sonora::kStripVolume] == 2 && bus.count[sonora::kStripPan] == 1 &&
          bus.count[sonora::kStripMute] == 3);
    CHECK(point(*plan, bus.first[sonora::kStripVolume], 1) == -12.0f);
    CHECK(point(*plan, bus.first[sonora::kStripPan], 0) == -0.5f);
    CHECK(point(*plan, bus.first[sonora::kStripMute], 2) == 1.0f);
    // Rows past the session's buses hold nothing; the Master is last.
    CHECK(plan->strips[1].count[sonora::kStripVolume] == 0);
    const sonora::PlanStrip& master = plan->strips[plan->strip_count - 1];
    CHECK(master.key == kMasterOutput);
    CHECK(master.count[sonora::kStripVolume] == 1 && master.count[sonora::kStripPan] == 0);
    CHECK(point(*plan, master.first[sonora::kStripVolume], 0) == -3.0f);
    CHECK(plan->tracks[0].auto_count[sonora::kAutoMute] == 1);
    CHECK(plan->send_lane_count == 2);
    bool level = false;
    bool pan = false;
    for (uint32_t i = 0; i < plan->send_lane_count; ++i) {
        const sonora::PlanSendLane& l = plan->send_lanes[i];
        CHECK(l.strip == 0 && l.slot == 2);
        if (l.param == sonora::kSendLaneLevel) {
            level = l.count == 2 && point(*plan, l.first, 1) == -20.0f;
        } else {
            pan = l.param == sonora::kSendLanePan && l.count == 1 && point(*plan, l.first, 0) == 0.25f;
        }
    }
    CHECK(level && pan);
    sonora::destroy_plan(plan);
    return 0;
}

// The model refuses both, so either is a broken document: the lane is left
// out, the strip's others still play.
int test_broken_lanes_are_left_out() {
    History h(new_session(SessionSettings{}));
    std::string error;
    CHECK(session(h, error));
    Snapshot s = h.current();
    auto edit = std::make_shared<EditState>(*s.edit);
    for (Bus& b : edit->buses) {
        for (auto& l : b.automation) {
            if (l->param == AutomationParam::Volume) {
                auto nan = std::make_shared<AutomationLane>(*l);
                nan->points[0].value = std::numeric_limits<float>::quiet_NaN();
                l = nan;
            }
            if (l->param == AutomationParam::Mute) {
                auto half = std::make_shared<AutomationLane>(*l);
                half->points[0].value = 0.5f;
                l = half;
            }
        }
    }
    s.edit = edit;
    PlaybackPlan* plan = nullptr;
    CHECK(build(s, plan, error));
    CHECK(plan->strips[0].count[sonora::kStripVolume] == 0);
    CHECK(plan->strips[0].count[sonora::kStripMute] == 0);
    CHECK(plan->strips[0].count[sonora::kStripPan] == 1);
    CHECK(plan->strips[plan->strip_count - 1].count[sonora::kStripVolume] == 1);
    sonora::destroy_plan(plan);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_strip_and_send_lanes_are_copied();
    failed += test_broken_lanes_are_left_out();
    if (failed != 0) {
        std::fprintf(stderr, "plan_builder_strip_lanes: %d failed\n", failed);
        return 1;
    }
    std::printf("plan_builder_strip_lanes: passed\n");
    return 0;
}
