// SPDX-License-Identifier: GPL-3.0-or-later
//
// Automation Dip (ADR-0363) from the interface side: which tracks a range
// reaches (range_targets), the controller's one-Compound dip, its held
// notices, and the automation.dip / automation.dip.repeat commands.
#include <QGuiApplication>
#include <QSignalSpy>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>

#include "edit_controller.h"
#include "peak_source.h"
#include "range_targets.h"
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

// Tracks 0-3 audio with a ride on tracks 0 and 1; track 4 is MIDI.
Snapshot rig() {
    Snapshot s = make_empty_session(5, kRate);
    auto edit = std::make_shared<EditState>(*s.edit);
    auto midi = std::make_shared<TrackEdit>(*edit->tracks[4]);
    midi->kind = TrackKind::Midi;
    edit->tracks[4] = midi;
    s.edit = edit;
    return s;
}

struct Rig {
    ModelDocument doc;
    EditController c;
    std::string why;
    Rig() : doc(rig()), c(doc) {
        c.set_viewport(1000, 200);
        for (int i = 0; i < 2; ++i) {
            EditAutomation op;
            op.track = id(i);
            op.param = AutomationParam::Volume;
            op.from = 0;
            op.to = kMaxInteger;
            op.points = {{0, 0.0f}, {kRate * 10, -6.0f}};
            doc.submit(op, why);
        }
    }
    Id id(int row) const { return doc.snapshot().edit->tracks[static_cast<std::size_t>(row)]->id; }
    const AutomationLane* lane(int row, AutomationParam p = AutomationParam::Volume) const {
        return doc.snapshot().edit->tracks[static_cast<std::size_t>(row)]->lane(p);
    }
    std::size_t depth() const { return doc.history().undo_depth(); }
};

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

bool near(double a, double b) { return std::fabs(a - b) < 1e-3; }

int test_range_targets() {
    Selection sel;
    CHECK(range_targets(sel, 5).empty());
    sel.track = 1;
    sel.tracks = 3;
    CHECK((range_targets(sel, 5) == std::vector<int>{1, 2, 3}));
    CHECK((range_targets(sel, 3) == std::vector<int>{1, 2}));
    sel.tracks = 1;
    sel.picked = {1, 3, 4};
    CHECK((range_targets(sel, 5) == std::vector<int>{1, 3, 4}));
    sel.track = 2;   // another gesture moved the selection: the picks are stale
    CHECK((range_targets(sel, 5) == std::vector<int>{2}));
    return 0;
}

int test_parse() {
    DipArgs base, out;
    std::string why;
    CHECK(parse_dip_args("db=-4;in=25;out=75;lane=trim", base, out, why));
    // lane=trim is the volume lane since ADR-0373.
    CHECK(out.db == -4 && out.in_ms == 25 && out.out_ms == 75 && out.param == AutomationParam::Volume);
    CHECK(parse_dip_args("db=2", base, out, why) && out.in_ms == base.in_ms);
    CHECK(!parse_dip_args("in=10", base, out, why) && why.find("db=") != std::string::npos);
    CHECK(!parse_dip_args("db=loud", base, out, why));
    CHECK(!parse_dip_args("db=-1;lane=pan", base, out, why));
    CHECK(!parse_dip_args("db=-1;speed=3", base, out, why));
    return 0;
}

int test_dip_on_a_run_is_one_undo() {
    Rig r;
    r.c.select_range(0, 2 * kRate, 4 * kRate, 3);
    const std::size_t depth = r.depth();
    const AutomationLane before = *r.lane(0);
    DipArgs a;
    a.db = -4;
    a.in_ms = 0;
    a.out_ms = 0;
    CHECK(r.c.automation_dip(a, r.why));
    CHECK(r.depth() == depth + 1);
    // Track 0 kept its ride and dropped 4 dB inside; track 2 had no lane.
    CHECK(near(value_at(*r.lane(0), 3 * kRate), value_at(before, 3 * kRate) - 4.0));
    CHECK(near(value_at(*r.lane(0), kRate), value_at(before, kRate)));
    CHECK(near(value_at(*r.lane(0), 6 * kRate), value_at(before, 6 * kRate)));
    CHECK(r.lane(2) != nullptr && near(value_at(*r.lane(2), 3 * kRate), -4.0));
    CHECK(r.lane(3) == nullptr);
    CHECK(r.c.undo(r.why));
    CHECK(*r.lane(0) == before && r.lane(2) == nullptr);
    return 0;
}

int test_dip_on_picked_tracks_and_midi_skipped() {
    Rig r;
    r.c.select_range(0, 2 * kRate, 4 * kRate, 1);
    CHECK(r.c.select_tracks({0, 2, 4}));
    CHECK((r.c.selected_tracks() == std::vector<int>{0, 2, 4}));
    const AutomationLane ride = *r.lane(1);
    DipArgs a;
    a.db = -3;
    CHECK(r.c.automation_dip(a, r.why));
    CHECK(r.lane(0) != nullptr && r.lane(2) != nullptr);
    CHECK(*r.lane(1) == ride);   // not picked: untouched
    CHECK(r.lane(3) == nullptr);
    // The MIDI track is left alone, and the operator is told.
    CHECK(r.c.take_follow_notice().find("MIDI") != std::string::npos);
    return 0;
}

int test_refusals_change_nothing() {
    Rig r;
    DipArgs a;
    r.c.select_track(0);
    const uint64_t rev = r.doc.snapshot().revision;
    CHECK(!r.c.automation_dip(a, r.why) && r.why.find("time range") != std::string::npos);
    r.c.select_range(4, kRate, 2 * kRate, 1);   // MIDI only
    CHECK(!r.c.automation_dip(a, r.why) && r.why.find("MIDI") != std::string::npos);
    r.c.select_range(0, kRate, 2 * kRate, 1);
    a.db = 60;
    CHECK(!r.c.automation_dip(a, r.why) && r.why.find("48 dB") != std::string::npos);
    a.db = -3;
    a.in_ms = -5;
    CHECK(!r.c.automation_dip(a, r.why));
    CHECK(r.doc.snapshot().revision == rev);
    return 0;
}

int test_off_mode_is_a_held_notice() {
    Rig r;
    TrackMix m = *r.doc.snapshot().mix.find(r.id(1));
    m.automation = AutomationMode::Off;
    CHECK(r.doc.submit(SetMix{m}, r.why));
    r.c.select_range(0, 2 * kRate, 4 * kRate, 2);
    DipArgs a;
    CHECK(r.c.automation_dip(a, r.why));
    const std::string notice = r.c.take_follow_notice();
    CHECK(notice.find("Off mode") != std::string::npos);
    CHECK(r.doc.snapshot().mix.find(r.id(1))->automation == AutomationMode::Off);
    CHECK(r.lane(1) != nullptr && r.lane(1)->points.size() > 2);   // written anyway
    return 0;
}

int test_commands() {
    Rig r;
    SyntheticPeakSource peaks(kRate, 120.0);
    SessionModel session(r.doc, peaks, true);
    CommandRegistry local;
    session.installCommands(local);
    QSignalSpy asked(&session, &SessionModel::automationDipRequested);
    QSignalSpy held(&session, &SessionModel::heldNotice);
    CommandContext none;
    std::string why;

    // No range: refused, and held where the operator will see it.
    CHECK(local.dispatch("automation.dip", none, why) == DispatchResult::Failed);
    CHECK(asked.isEmpty() && held.size() == 1);

    EditController& c = session.controller();
    c.select_range(0, 2 * kRate, 4 * kRate, 2);
    CHECK(local.dispatch("automation.dip", none, why) == DispatchResult::Ok);
    CHECK(asked.size() == 1 && asked.at(0).at(0).toDouble() == -3.0 &&
          asked.at(0).at(3).toString() == "volume" && asked.at(0).at(4).toInt() == 2);

    CommandContext arg;
    arg.argument = "db=-5;in=100;out=100";
    const std::size_t depth = r.depth();
    CHECK(local.dispatch("automation.dip", arg, why) == DispatchResult::Ok);
    CHECK(r.depth() == depth + 1);
    arg.argument = "in=10";
    held.clear();
    CHECK(local.dispatch("automation.dip", arg, why) == DispatchResult::Failed);
    CHECK(held.size() == 1);

    // Repeat applies the last values (-5 dB) once more, one more undo step.
    CHECK(local.dispatch("automation.dip.repeat", none, why) == DispatchResult::Ok);
    CHECK(r.depth() == depth + 2);
    const double twice = value_at(*r.lane(0), 3 * kRate);
    CHECK(near(twice, -1.8 - 10.0));   // the ride at 3 s is -1.8; two dips of -5
    return 0;
}

int test_new_session_forgets_the_last_dip() {
    Rig r;
    r.c.select_range(0, 2 * kRate, 4 * kRate, 1);
    DipArgs a;
    a.db = -9;
    CHECK(r.c.automation_dip(a, r.why));
    CHECK(r.c.dip_last().db == -9);
    r.c.document_replaced();
    CHECK(r.c.dip_last().db == DipArgs{}.db);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (test_range_targets() != 0) return 1;
    if (test_parse() != 0) return 1;
    if (test_dip_on_a_run_is_one_undo() != 0) return 1;
    if (test_dip_on_picked_tracks_and_midi_skipped() != 0) return 1;
    if (test_refusals_change_nothing() != 0) return 1;
    if (test_off_mode_is_a_held_notice() != 0) return 1;
    if (test_commands() != 0) return 1;
    if (test_new_session_forgets_the_last_dip() != 0) return 1;
    std::printf("test_automation_dip: ok\n");
    return 0;
}
