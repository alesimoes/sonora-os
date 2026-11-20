// SPDX-License-Identifier: GPL-3.0-or-later
//
// The group override (ui.group_override_modifier): Ctrl+Shift on a control
// changes that track and none of its group. Mute, solo, fader (press, drag,
// wheel) and pan; the scope is latched at the press; the chord is read before
// Ctrl alone, so it never also toggles solo safe or record safe, and it is not
// a fine adjust. Without it a group moves as it always did. Then Record leaves
// the group UI: a new group has no arm bit, a legacy one can be cleared and
// never set.
#include <QGuiApplication>
#include <cmath>
#include <cstdio>

#include "fader_taper.h"
#include "edit_controller.h"
#include "group_modifier.h"
#include "mix_hold_rig.h"
#include "register_types.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;
using sonora::ui::testing::HoldRig;
using api::Gesture;
using api::ParamId;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

constexpr int kOverride = Qt::ControlModifier | Qt::ShiftModifier;
constexpr std::uint8_t kLinks = model::kGroupVolume | model::kGroupMute | model::kGroupSolo;

bool near(double a, double b, double eps = 1e-3) { return std::fabs(a - b) <= eps; }

// Tracks 0..2 grouped as "Kit", the group on.
bool kit(HoldRig& r, std::uint8_t attrs = kLinks) {
    std::string why;
    if (!r.connect()) return false;
    if (!r.session.controller().group_tracks(0, 3, "Kit", attrs, why)) return false;
    r.settle();
    r.sent.clear();
    return true;
}

int chord_reading() {
    CHECK(overrideGroup(kOverride));
    CHECK(!overrideGroup(Qt::ControlModifier) && !overrideGroup(Qt::ShiftModifier));
    CHECK(!overrideGroup(0) && !overrideGroup(Qt::AltModifier | Qt::ControlModifier));
    CHECK(scopeFor(kOverride) == GroupScope::Alone && scopeFor(0) == GroupScope::Linked);
    CHECK(scopeModifiers(GroupScope::Alone) == kOverride && scopeModifiers(GroupScope::Linked) == 0);
    HoldRig r(4);
    // Ctrl alone is the fine adjust; Ctrl+Shift is not.
    CHECK(r.session.fineAdjust(Qt::ControlModifier) && !r.session.fineAdjust(kOverride));
    CHECK(!r.session.fineAdjust(0) && r.session.overridesGroup(kOverride));
    return 0;
}

// The override goes first: it must not also be solo safe (Ctrl).
int alone_mute_and_solo() {
    HoldRig r(4);
    CHECK(kit(r));
    const uint64_t rev = r.doc.revision();
    CHECK(r.mixer.muteClick(0, kOverride));
    r.settle();
    CHECK(r.session.mutes()[0] && !r.session.mutes()[1] && !r.session.mutes()[2]);
    CHECK(r.doc.revision() == rev + 1);
    CHECK(r.mixer.soloClick(1, kOverride));
    r.settle();
    CHECK(r.session.solos()[1] && !r.session.solos()[0] && !r.session.solos()[2]);
    CHECK(!r.session.soloSafes()[1] && !r.session.soloSafes()[0]);
    // Plain: the group follows, as before.
    std::string why;
    CHECK(r.session.controller().toggle_mute(1, why));
    r.settle();
    CHECK(r.session.mutes()[1] && r.session.mutes()[2] && r.session.mutes()[0] == r.session.mutes()[1]);
    return 0;
}

// One SetMix, so one undo step: the track alone goes back. On the controller
// over a local document, where an undo is immediate.
int alone_is_one_undo_step() {
    ModelDocument doc(make_empty_session(4, 48000));
    EditController c(doc);
    std::string why;
    CHECK(c.group_tracks(0, 3, "Kit", kLinks, why));
    const auto muted = [&](int i) {
        const model::TrackMix* m = c.snapshot().mix.find(c.snapshot().edit->tracks[i]->id);
        return m != nullptr && m->mute;
    };
    const std::uint64_t rev = doc.revision();
    const std::size_t depth = doc.history().undo_depth();
    CHECK(c.toggle_mute(0, why, GroupScope::Alone));
    CHECK(doc.revision() == rev + 1 && muted(0) && !muted(1) && !muted(2));
    CHECK(doc.history().undo_depth() == depth + 1);
    // Linked: the group is one more step, not one per member.
    CHECK(c.toggle_mute(1, why));
    CHECK(doc.history().undo_depth() == depth + 2);
    CHECK(muted(1) && muted(2));
    CHECK(c.undo(why) && doc.history().undo_depth() == depth + 1);
    return 0;
}

int ctrl_alone_still_solo_safe() {
    HoldRig r(4);
    CHECK(kit(r));
    CHECK(r.mixer.soloClick(0, Qt::ControlModifier));
    r.settle();
    CHECK(r.session.soloSafes()[0] && !r.session.solos()[0]);
    return 0;
}

int overlap_moves_only_the_pressed_track() {
    HoldRig r(4);
    CHECK(kit(r));
    std::string why;
    CHECK(r.session.controller().group_track_list({2, 3}, "Room", kLinks, -1, why));
    r.settle();
    // Track 2 is in both groups; alone, neither group follows.
    CHECK(r.mixer.muteClick(2, kOverride));
    r.settle();
    CHECK(r.session.mutes()[2] && !r.session.mutes()[0] && !r.session.mutes()[1] &&
          !r.session.mutes()[3]);
    return 0;
}

int alone_ride_touches_one_track() {
    HoldRig r(4);
    CHECK(kit(r));
    const int req = r.requests;
    r.mixer.beginRide(0, kOverride);
    for (int i = 0; i < 60; ++i) r.mixer.ride(0, -1, 2000, false);
    r.settle();
    const double up = r.mixer.rideGain();
    CHECK(up > 0.0);
    CHECK(r.count(0, ParamId::Gain, Gesture::Touch) == 1 && r.count(0, ParamId::Gain, Gesture::Move) > 0);
    for (uint32_t t = 1; t < 4; ++t) {
        CHECK(r.count(t, ParamId::Gain, Gesture::Touch) == 0);
        CHECK(r.count(t, ParamId::Gain, Gesture::Move) == 0);
    }
    r.mixer.endRide(0);
    r.settle();
    CHECK(r.count(0, ParamId::Gain, Gesture::Release) == 1);
    for (uint32_t t = 1; t < 4; ++t) CHECK(r.count(t, ParamId::Gain, Gesture::Release) == 0);
    CHECK(r.requests == req + 1);
    CHECK(near(r.session.stripGain(0), up) && near(r.session.stripGain(1), 0.0) &&
          near(r.session.stripGain(2), 0.0));
    // The next press without the chord is the group's again: the latch ended
    // with the ride.
    r.sent.clear();
    r.mixer.beginRide(0);
    r.mixer.ride(0, -10, 2000, false);
    CHECK(r.count(1, ParamId::Gain, Gesture::Touch) == 1);
    r.mixer.endRide(0);
    return 0;
}

// The scope is the press's: ride() takes no modifiers, so the keys let go
// mid-drag cannot hand the move to the group.
int ride_scope_is_latched() {
    HoldRig r(4);
    CHECK(kit(r));
    r.mixer.beginRide(1, kOverride);
    r.mixer.ride(1, -20, 400, false);   // keys released here
    r.mixer.ride(1, -20, 400, false);
    r.mixer.endRide(1);
    r.settle();
    CHECK(r.count(0, ParamId::Gain, Gesture::Move) == 0 && r.count(2, ParamId::Gain, Gesture::Move) == 0);
    CHECK(near(r.session.stripGain(0), 0.0) && r.session.stripGain(1) > 0.0);
    return 0;
}

int pan_hold_touches_one_track() {
    HoldRig r(4);
    CHECK(kit(r));
    const int req = r.requests;
    r.mixer.beginPan(1, kOverride);
    for (int i = 0; i < 10; ++i) r.mixer.panDrag(1, 5, 400, false);
    r.mixer.endPan(1);
    r.settle();
    CHECK(r.count(1, ParamId::Pan, Gesture::Touch) == 1 && r.count(1, ParamId::Pan, Gesture::Release) == 1);
    for (uint32_t t : {0u, 2u, 3u}) {
        CHECK(r.count(t, ParamId::Pan, Gesture::Touch) == 0 && r.count(t, ParamId::Pan, Gesture::Move) == 0);
    }
    CHECK(r.requests == req + 1 && r.session.stripPan(1) > 0.0 && near(r.session.stripPan(0), 0.0));
    return 0;
}

int wheel_alone() {
    HoldRig r(4);
    CHECK(kit(r));
    r.mixer.wheelRide(0, -4, 400, false, kOverride);
    r.mixer.wheelRide(0, -4, 400, false, kOverride);
    CHECK(r.mixer.rideTrack() == 0);
    r.mixer.endRide(0);
    r.settle();
    CHECK(r.count(0, ParamId::Gain, Gesture::Touch) == 1);
    CHECK(r.count(1, ParamId::Gain, Gesture::Touch) == 0 && r.count(2, ParamId::Gain, Gesture::Touch) == 0);
    CHECK(near(r.session.stripGain(1), 0.0) && r.session.stripGain(0) > 0.0);
    return 0;
}

// The fader without a live path is a SetMix per step: still one track.
int plain_set_gain_scope() {
    HoldRig r(4);
    CHECK(kit(r));
    r.session.setGain(0, -6.0, kOverride);
    r.settle();
    CHECK(near(r.session.stripGain(0), -6.0) && near(r.session.stripGain(1), 0.0));
    r.session.setGain(0, -9.0);
    r.settle();
    CHECK(r.session.stripGain(1) < -0.5);   // linked again: the group follows
    return 0;
}

// Ctrl+Shift on arm is the group override, not Record Safe.
int arm_chord_is_not_record_safe() {
    HoldRig r(4);
    CHECK(kit(r));
    r.shell.armClick(0, kOverride, {});
    r.settle();
    CHECK(!r.session.recordSafes()[0]);
    r.shell.armClick(0, Qt::ControlModifier, {});
    r.settle();
    CHECK(r.session.recordSafes()[0]);
    return 0;
}

// The Track menu offers "This Track Only" for a track in a group that is on.
int track_menu_entries_follow_the_group() {
    HoldRig r(4);
    CHECK(r.connect());
    CHECK(!r.session.inActiveGroup(0));
    std::string why;
    CHECK(r.session.controller().group_tracks(0, 3, "Kit", kLinks, why));
    r.settle();
    CHECK(r.session.inActiveGroup(0) && r.session.inActiveGroup(2) && !r.session.inActiveGroup(3));
    CHECK(r.session.toggleAlone("mute", 1));
    r.settle();
    CHECK(r.session.mutes()[1] && !r.session.mutes()[0] && !r.session.mutes()[2]);
    CHECK(r.session.toggleAlone("solo", 2));
    r.settle();
    CHECK(r.session.solos()[2] && !r.session.solos()[0] && !r.session.solos()[1]);
    // A group that is off is not offered the entries.
    CHECK(r.session.controller().toggle_group_suspend(0, why));
    r.settle();
    CHECK(!r.session.inActiveGroup(0));
    return 0;
}

int new_group_has_no_record() {
    HoldRig r(4);
    CHECK(r.connect());
    CHECK(r.session.controller().select_tracks({0, 1}));
    CHECK(r.session.createGroup("Kit", "both", {"volume", "mute", "solo", "record", "selection"}, -1));
    r.settle();
    const auto& g = r.session.controller().snapshot().edit->groups;
    CHECK(g.size() == 1 && (g[0].attrs & model::kGroupArm) == 0);
    CHECK((g[0].attrs & model::kGroupVolume) != 0 && (g[0].attrs & model::kGroupSolo) != 0);
    // It cannot be set from the interface either.
    CHECK(!r.mixer.toggleGroupAttribute(0, "arm"));
    CHECK((r.session.controller().snapshot().edit->groups[0].attrs & model::kGroupArm) == 0);
    return 0;
}

int legacy_arm_link_loads_and_clears() {
    HoldRig r(4);
    CHECK(kit(r, kLinks | model::kGroupArm));
    CHECK((r.session.controller().snapshot().edit->groups[0].attrs & model::kGroupArm) != 0);
    CHECK(r.mixer.groupSummaries()[0].contains(QStringLiteral("Arm")));
    CHECK(r.mixer.toggleGroupAttribute(0, "arm"));   // cleared
    r.settle();
    CHECK((r.session.controller().snapshot().edit->groups[0].attrs & model::kGroupArm) == 0);
    CHECK(!r.mixer.toggleGroupAttribute(0, "arm"));  // and not set again
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    // The chord before Ctrl alone: the Ctrl+Shift cases run first.
    if (chord_reading() != 0) return 1;
    if (alone_mute_and_solo() != 0) return 1;
    if (alone_is_one_undo_step() != 0) return 1;
    if (ctrl_alone_still_solo_safe() != 0) return 1;
    if (overlap_moves_only_the_pressed_track() != 0) return 1;
    if (alone_ride_touches_one_track() != 0) return 1;
    if (ride_scope_is_latched() != 0) return 1;
    if (pan_hold_touches_one_track() != 0) return 1;
    if (wheel_alone() != 0) return 1;
    if (plain_set_gain_scope() != 0) return 1;
    if (arm_chord_is_not_record_safe() != 0) return 1;
    if (track_menu_entries_follow_the_group() != 0) return 1;
    if (new_group_has_no_record() != 0) return 1;
    if (legacy_arm_link_loads_and_clears() != 0) return 1;
    std::printf("ui group override: all checks passed\n");
    return 0;
}
