// SPDX-License-Identifier: GPL-3.0-or-later
//
// A whole-lane clear (ADR-0372): EditAutomation over the full range with no
// points removes the lane, undoes to the same points, and the three lanes of a
// track in a Compound undo as one step.
#include <cstdio>
#include <vector>

#include "model_test.h"

using namespace model_test;

namespace {

EditAutomation whole(Id track, AutomationParam param, std::vector<AutomationPoint> points) {
    return EditAutomation{track, param, 0, kMaxInteger, std::move(points)};
}

const AutomationLane* lane_of(const Snapshot& s, AutomationParam p) {
    return s.edit->tracks[0]->lane(p);
}

int whole_lane_clear_undoes_as_one_step() {
    History h(new_session(settings()));
    Ids ids(h.current());
    const AddTrack vox = add_track(ids, "Vox");
    CHECK_APPLY(h, vox);
    const std::vector<AutomationPoint> vol{{0, -6.0f}, {48000, 0.0f}};
    CHECK_APPLY(h, whole(vox.track, AutomationParam::Volume, vol));
    CHECK_APPLY(h, whole(vox.track, AutomationParam::Pan, {{0, -1.0f}, {10, 1.0f}}));
    CHECK_APPLY(h, whole(vox.track, AutomationParam::VolumeTrim, {{0, 3.0f}}));
    const Snapshot drawn = h.current();
    const std::size_t depth = h.undo_depth();

    CHECK_APPLY(h, whole(vox.track, AutomationParam::Volume, {}));
    CHECK(h.undo_depth() == depth + 1);
    CHECK(lane_of(h.current(), AutomationParam::Volume) == nullptr);
    CHECK(lane_of(h.current(), AutomationParam::Pan) != nullptr);
    CHECK(invariants_hold(h.current()));
    CHECK(h.undo());
    CHECK(lane_of(h.current(), AutomationParam::Volume)->points == vol);

    Compound all;
    all.label = "Clear Automation";
    for (AutomationParam p :
         {AutomationParam::Volume, AutomationParam::Pan, AutomationParam::VolumeTrim}) {
        all.ops.emplace_back(whole(vox.track, p, {}));
    }
    CHECK_APPLY(h, all);
    CHECK(h.undo_depth() == depth + 1);
    CHECK(h.current().edit->tracks[0]->automation.empty());
    CHECK(h.undo());
    CHECK(lane_of(h.current(), AutomationParam::Volume)->points == vol);
    CHECK(lane_of(h.current(), AutomationParam::Pan)->points ==
          lane_of(drawn, AutomationParam::Pan)->points);
    CHECK(lane_of(h.current(), AutomationParam::VolumeTrim)->points ==
          lane_of(drawn, AutomationParam::VolumeTrim)->points);
    return 0;
}

}  // namespace

int main() {
    if (whole_lane_clear_undoes_as_one_step() != 0) return 1;
    std::printf("test_automation_clear: ok\n");
    return 0;
}
