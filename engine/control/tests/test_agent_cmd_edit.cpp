// SPDX-License-Identifier: GPL-3.0-or-later
// ADR-0380 E2b: the Edit menu's range edits and the automation lane
// commands the engine stages for the agent, on named tracks and frames;
// nothing outside the range moves.
#include "agent_cmd_rig.h"

using namespace cmd_rig;

namespace {

void clear_and_cut() {
    model::Snapshot s = session(2);
    std::string why;
    const std::string both = "tracks=" + trk(s, 0) + "," + trk(s, 1);
    CHECK(run(s, "edit.clear", both + " from=96000 to=144000", -1, why));
    for (std::size_t i = 0; i < 2; ++i) {
        const model::Playlist& p = active(s, i);
        CHECK(p.regions.size() == 2);
        if (p.regions.size() != 2) continue;
        CHECK(p.regions[0].position == 0 && p.regions[0].end() == 96000);
        CHECK(p.regions[1].position == 144000 && p.regions[1].end() == kRegionLength);
    }
    // A range over a whole region removes it, split nothing.
    CHECK(run(s, "edit.cut", "tracks=" + trk(s, 0) + " from=0 to=96000", -1, why));
    CHECK(active(s, 0).regions.size() == 1);
    CHECK(!run(s, "edit.clear", both + " from=10 to=10", -1, why) && mentions(why, "before"));
    CHECK(!run(s, "edit.clear", "from=0 to=10", -1, why) && mentions(why, "tracks="));
}

void time_edits() {
    model::Snapshot s = session(1);
    std::string why;
    const std::string t = "tracks=" + trk(s, 0);
    CHECK(run(s, "edit.delete_time", t + " from=48000 to=96000", -1, why));
    CHECK(active(s, 0).regions.size() == 2);
    CHECK(active(s, 0).regions[1].position == 48000);
    CHECK(active(s, 0).regions[1].end() == kRegionLength - 48000);

    CHECK(run(s, "edit.insert_time", t + " from=24000 to=72000", -1, why));
    CHECK(active(s, 0).regions.size() == 3);
    CHECK(active(s, 0).regions[1].position == 72000);

    CHECK(run(s, "edit.trim_start_to_insertion", t + " at=80000", -1, why));
    CHECK(active(s, 0).regions[1].position == 80000);
    CHECK(run(s, "edit.trim_end_to_insertion", t + " at=0", -1, why) == false);   // nothing under it
}

void automation_lanes() {
    model::Snapshot s = session(2);
    std::string why;
    model::EditAutomation ride;
    ride.track = track(s, 0).id;
    ride.param = model::AutomationParam::Volume;
    ride.from = 0;
    ride.to = 96001;   // half-open: the last point must lie inside
    ride.points = {{0, 0.0f}, {48000, -6.0f}, {96000, 0.0f}};
    CHECK(apply(s, model::Operation(ride)));
    CHECK(track(s, 0).lane(model::AutomationParam::Volume) != nullptr);
    CHECK(run(s, "automation.clear_lane", "0", 0, why));
    const model::AutomationLane* lane = track(s, 0).lane(model::AutomationParam::Volume);
    CHECK(lane == nullptr || lane->points.size() <= 1);
    CHECK(!run(s, "automation.clear_lane", "param=2", 0, why) && mentions(why, "volume"));

    CHECK(run(s, "automation.dip", "tracks=" + trk(s, 0) + "," + trk(s, 1) +
                                       " from=48000 to=96000 db=-6 ramp_in=480 ramp_out=480",
              -1, why));
    CHECK(track(s, 1).lane(model::AutomationParam::Volume) != nullptr);
    CHECK(run(s, "automation.clear_track", "", 1, why));
    lane = track(s, 1).lane(model::AutomationParam::Volume);
    CHECK(lane == nullptr || lane->points.size() <= 1);
    CHECK(!run(s, "automation.dip", "tracks=" + trk(s, 0) + " from=0 to=10", -1, why) &&
          mentions(why, "db"));
}

}  // namespace

int main() {
    clear_and_cut();
    time_edits();
    automation_lanes();
    if (failures != 0) return 1;
    std::puts("agent_cmd_edit: ok");
    return 0;
}
