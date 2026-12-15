// SPDX-License-Identifier: GPL-3.0-or-later
//
// An aux return's and the Master's rides on the control thread (ADR-0027
// §10): a strip write becomes a PassWrite on its strip key, and a pass of
// them one EditAutomation on the bus or on kMasterOutput that the document
// takes; a write on a bus the document no longer holds, or on a parameter
// other than the volume, is dropped.
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/automation_writer.h"
#include "sonora/model/history.h"
#include "sonora/model/operations.h"
#include "sonora/plan_strip_lanes.h"

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

using namespace sonora;

constexpr model::Id kBus = 40;

AutomationWrite strip_write(uint64_t key, uint64_t frame, float value) {
    AutomationWrite w{};
    w.pass = 1;
    w.epoch = 1;
    w.track_id = key;
    w.track = 0;
    w.param = static_cast<uint8_t>(kWriteStripFlag | kStripVolume);
    w.frame = frame;
    w.frames = 64;
    w.value = value;
    return w;
}

int test_a_pass_becomes_the_strips_edit() {
    model::History h(model::new_session(model::SessionSettings{}));
    std::string error;
    CHECK(h.apply(model::AddBus{kBus, "Aux", model::BusMix{}}, error));
    const model::Snapshot& doc = h.current();

    PassWrite p;
    CHECK(strip_pass_write(strip_write(kBus, 0, -6.0f), doc, p));
    CHECK(p.track == kBus && p.param == model::AutomationParam::Volume && p.value == -6.0f);
    CHECK(strip_pass_write(strip_write(model::kMasterOutput, 0, -3.0f), doc, p));
    CHECK(!strip_pass_write(strip_write(kBus + 1, 0, -6.0f), doc, p));
    AutomationWrite pan = strip_write(kBus, 0, 0.5f);
    pan.param = static_cast<uint8_t>(kWriteStripFlag | kStripPan);
    CHECK(!strip_pass_write(pan, doc, p));
    AutomationWrite track = strip_write(kBus, 0, -6.0f);
    track.param = 0;
    CHECK(!strip_pass_write(track, doc, p));

    std::vector<PassWrite> writes;
    for (uint64_t f = 0; f < 640; f += 64) {
        CHECK(strip_pass_write(strip_write(kBus, f, -6.0f), doc, p));
        writes.push_back(p);
    }
    const std::vector<model::EditAutomation> edits = automation_pass_edits(doc, writes, 0);
    CHECK(edits.size() == 1);
    CHECK(edits[0].track == kBus && edits[0].param == model::AutomationParam::Volume);
    // A pass steps from what the lane played there (no lane: no offset) to
    // the ride, at the same frame, as a track's does.
    CHECK(edits[0].points.size() >= 2);
    if (edits[0].points.size() >= 2) {
        CHECK(edits[0].points[0].at == 0 && edits[0].points[0].value == 0.0f);
        CHECK(edits[0].points[1].at == 0 && edits[0].points[1].value == -6.0f);
    }
    CHECK(h.apply(edits[0], error));
    bool found = false;
    const model::AutomationLane* l =
        strip_lane(h.current(), kBus, model::AutomationParam::Volume, found);
    CHECK(found && l != nullptr && l->points.size() >= 2 && l->points[1].value == -6.0f);
    return 0;
}

}  // namespace

int main() {
    if (test_a_pass_becomes_the_strips_edit() != 0) {
        std::fprintf(stderr, "strip_rides: failed\n");
        return 1;
    }
    std::printf("strip_rides: passed\n");
    return 0;
}
