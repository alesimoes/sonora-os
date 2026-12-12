// SPDX-License-Identifier: GPL-3.0-or-later
//
// Clear a whole automation lane (ADR-0372): clear_lane_op, the controller's
// whole-lane and whole-track clears (one undo step, selection ignored, empty
// lanes skipped), the refusal while a writing mode rolls, the two commands
// with their held notice, the button's disabled state, and what the strip
// plays after the clear.
#include <QGuiApplication>
#include <QSignalSpy>
#include <cmath>
#include <cstdio>
#include <string>

#include "automation_edit.h"
#include "edit_controller.h"
#include "mix_hold_rig.h"
#include "peak_source.h"
#include "session_model.h"
#include "sonora/command.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::model;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

constexpr uint32_t kRate = 48000;

bool seed(ModelDocument& doc, int track, AutomationParam p, std::vector<AutomationPoint> pts) {
    EditAutomation op;
    op.track = doc.snapshot().edit->tracks[static_cast<std::size_t>(track)]->id;
    op.param = p;
    op.from = 0;
    op.to = kMaxInteger;
    op.points = std::move(pts);
    std::string why;
    return doc.submit(op, why);
}

struct Rig {
    ModelDocument doc{make_empty_session(2, kRate)};
    EditController c{doc};
    std::string why;
    Rig() {
        c.set_default_lane_span(LaneSpan::Full);
        c.set_viewport(1000, 600);
        seed(doc, 0, AutomationParam::Volume,
             {{0, -20.0f}, {120000, -10.0f}, {240000, 0.0f}, {360000, -30.0f}});
        seed(doc, 0, AutomationParam::Pan, {{0, -0.5f}, {100000, 0.5f}});
    }
    const AutomationLane* lane(int row, AutomationParam p) const {
        return doc.snapshot().edit->tracks[static_cast<std::size_t>(row)]->lane(p);
    }
    std::size_t depth() const { return doc.history().undo_depth(); }
    void mode(int row, AutomationMode m) {
        TrackMix mix = *doc.snapshot().mix.find(doc.snapshot().edit->tracks[row]->id);
        mix.automation = m;
        doc.submit(SetMix{mix}, why);
    }
};

int test_op_builder() {
    AutomationLane empty;
    empty.param = AutomationParam::Pan;
    EditAutomation out;
    CHECK(!clear_lane_op(1, empty, out));
    AutomationLane full = empty;
    full.points = {{0, 0.0f}, {10, 0.5f}};
    CHECK(clear_lane_op(7, full, out));
    CHECK(out.track == 7 && out.param == AutomationParam::Pan && out.from == 0 &&
          out.to == kMaxInteger && out.points.empty());
    return 0;
}

int test_lane_clear_ignores_the_selection_and_is_one_undo() {
    Rig r;
    const auto before = *r.lane(0, AutomationParam::Volume);
    // A range selected on the lane: Edit > Clear keeps what is outside it.
    const ViewState& v = r.c.view();
    CHECK(r.c.toggle_autolanes(0, r.why));
    r.c.set_tool(Tool::Select);
    const double y = v.autolane_y(0, 0, 0.5f);
    const auto xf = [&](Frames f) { return static_cast<double>(f) / v.fpp; };
    CHECK(r.c.press(xf(60000), y, r.why) && r.c.release(xf(300000), y, r.why));
    CHECK(r.c.selection().autolane == 0);
    CHECK(r.c.lane_has_points(0, 0) && !r.c.lane_has_points(1, 0) && !r.c.lane_has_points(0, 2));

    const std::size_t depth = r.depth();
    CHECK(r.c.clear_automation_lane(0, 0, false, r.why));
    CHECK(r.why.find("Cleared Volume") == 0 && r.why.find("Undo") != std::string::npos);
    CHECK(r.depth() == depth + 1);
    CHECK(r.lane(0, AutomationParam::Volume) == nullptr);       // the lane is gone, not trimmed
    CHECK(r.lane(0, AutomationParam::Pan) != nullptr);           // the others are not touched
    CHECK(!r.c.lane_has_points(0, 0));
    CHECK(r.c.undo(r.why));
    CHECK(r.depth() == depth);
    CHECK(r.lane(0, AutomationParam::Volume) != nullptr &&
          r.lane(0, AutomationParam::Volume)->points == before.points);

    // Edit > Clear still clears only the selected range.
    CHECK(r.c.clear(r.why));
    const AutomationLane* kept = r.lane(0, AutomationParam::Volume);
    CHECK(kept != nullptr && !kept->points.empty() && kept->points != before.points);
    return 0;
}

int test_empty_lane_is_no_edit() {
    Rig r;
    const std::size_t depth = r.depth();
    CHECK(!r.c.clear_automation_lane(1, 0, false, r.why));
    CHECK(r.why.find("no automation") != std::string::npos);
    CHECK(!r.c.clear_automation_lane(0, 2, false, r.why));
    CHECK(!r.c.clear_automation_lane(0, 9, false, r.why));
    CHECK(!r.c.clear_automation_lane(5, 0, false, r.why));
    CHECK(!r.c.clear_automation_track(1, false, r.why));
    CHECK(r.depth() == depth);
    return 0;
}

int test_track_clear_is_one_undo_and_skips_empty_lanes() {
    Rig r;
    const std::size_t depth = r.depth();
    CHECK(r.c.clear_automation_track(0, false, r.why));
    CHECK(r.depth() == depth + 1);
    CHECK(r.lane(0, AutomationParam::Volume) == nullptr && r.lane(0, AutomationParam::Pan) == nullptr);
    CHECK(r.c.undo(r.why));
    CHECK(r.depth() == depth);
    CHECK(r.lane(0, AutomationParam::Volume) != nullptr && r.lane(0, AutomationParam::Pan) != nullptr);
    return 0;
}

int test_refused_while_a_writing_mode_rolls() {
    Rig r;
    const char* const held = "stop the transport before clearing a lane that is being written";
    for (AutomationMode m : {AutomationMode::Touch, AutomationMode::Latch, AutomationMode::Write,
                             AutomationMode::Trim, AutomationMode::WriteTrim}) {
        r.mode(0, m);
        const std::size_t depth = r.depth();
        CHECK(!r.c.clear_automation_lane(0, 0, true, r.why) && r.why == held);
        CHECK(!r.c.clear_automation_track(0, true, r.why) && r.why == held);
        CHECK(r.depth() == depth && r.lane(0, AutomationParam::Volume) != nullptr);
    }
    // Stopped, a writing mode clears; rolling in Read or Off clears too.
    r.mode(0, AutomationMode::Latch);
    CHECK(r.c.clear_automation_lane(0, 0, false, r.why));
    CHECK(r.c.undo(r.why));
    for (AutomationMode m : {AutomationMode::Read, AutomationMode::Off}) {
        r.mode(0, m);
        CHECK(r.c.clear_automation_lane(0, 0, true, r.why));
        CHECK(r.c.undo(r.why));
    }
    return 0;
}

int test_commands_and_held_notice() {
    Rig r;
    SyntheticPeakSource peaks(kRate, 120.0);
    SessionModel session(r.doc, peaks, true);
    CommandRegistry local;
    session.installCommands(local);
    QSignalSpy held(&session, &SessionModel::heldNotice);
    std::string why;
    CommandContext lane0;
    lane0.target = 0;
    lane0.argument = "1";   // Pan
    CHECK(session.autolaneHasPoints(0, 0) && session.autolaneHasPoints(0, 1) &&
          !session.autolaneHasPoints(0, 2));
    CHECK(local.dispatch("automation.clear_lane", lane0, why) == DispatchResult::Ok);
    CHECK(r.lane(0, AutomationParam::Pan) == nullptr && r.lane(0, AutomationParam::Volume) != nullptr);
    CHECK(!session.autolaneHasPoints(0, 1) && held.isEmpty());

    // Nothing left on that lane: refused, held.
    CHECK(local.dispatch("automation.clear_lane", lane0, why) == DispatchResult::Failed);
    CHECK(held.size() == 1);
    CommandContext bad;
    bad.target = 0;
    CHECK(local.dispatch("automation.clear_lane", bad, why) == DispatchResult::Failed);

    // Latch and rolling: refused with the reason, held, nothing changes.
    r.mode(0, AutomationMode::Latch);
    TransportSnapshot t;
    t.state = TransportMode::Rolling;
    session.onTransport(t, true);
    held.clear();
    CommandContext track0;
    track0.target = 0;
    const std::size_t depth = r.depth();
    CHECK(local.dispatch("automation.clear_track", track0, why) == DispatchResult::Failed);
    CHECK(held.size() == 1 && held.at(0).at(0).toString().contains("stop the transport"));
    CHECK(r.depth() == depth);
    t.state = TransportMode::Stopped;
    session.onTransport(t, true);
    CHECK(local.dispatch("automation.clear_track", track0, why) == DispatchResult::Ok);
    CHECK(r.lane(0, AutomationParam::Volume) == nullptr);
    return 0;
}

// Read plays the lane, so the fader shows it; with no lane left it must show
// the document's static value, not the last value the lane held.
int test_read_shows_the_static_value_after_the_clear() {
    sonora::ui::testing::HoldRig r(2);
    CHECK(r.connect());
    TrackMix m = *r.doc.snapshot().mix.find(r.doc.snapshot().edit->tracks[0]->id);
    m.gain_db = -3.0f;
    m.pan = 0.25f;
    std::string why;
    CHECK(r.doc.submit(SetMix{m}, why));
    r.settle();
    CHECK(r.session.automationModes()[0] == "Read");
    EditAutomation lane;
    lane.track = m.track;
    lane.param = AutomationParam::Volume;
    lane.from = 0;
    lane.to = kMaxInteger;
    lane.points = {{0, -10.0f}, {48000, -20.0f}};
    CHECK(r.doc.submit(lane, why));
    r.settle();
    CHECK(r.mixer.faderLanes()[0] && std::fabs(r.mixer.faderLaneGains()[0] + 13.0) < 1e-3);  // -3 + -10 (ADR-0373)

    CommandContext ctx;
    ctx.target = 0;
    ctx.argument = "0";
    CHECK(r.router.local().dispatch("automation.clear_lane", ctx, why) == DispatchResult::Ok);
    r.settle();
    CHECK(!r.mixer.faderLanes()[0]);                       // the strip is no longer lane-driven
    CHECK(std::fabs(r.session.stripGain(0) + 3.0) < 1e-3);  // it shows the static gain
    CHECK(std::fabs(r.session.stripPan(0) - 0.25) < 1e-3);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (test_op_builder() != 0) return 1;
    if (test_lane_clear_ignores_the_selection_and_is_one_undo() != 0) return 1;
    if (test_empty_lane_is_no_edit() != 0) return 1;
    if (test_track_clear_is_one_undo_and_skips_empty_lanes() != 0) return 1;
    if (test_refused_while_a_writing_mode_rolls() != 0) return 1;
    if (test_commands_and_held_notice() != 0) return 1;
    if (test_read_shows_the_static_value_after_the_clear() != 0) return 1;
    std::printf("test_automation_clear: ok\n");
    return 0;
}
