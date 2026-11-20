// SPDX-License-Identifier: GPL-3.0-or-later
//
// A held pan or fader (ui.mix_move_latency, slice A): while the hand is on
// the control only ParameterChange Touch, Move and Release reach the engine
// and the document is not touched; the release commits ONE SetMix (none
// where a lane writes the pass, none where the value ended where it began);
// Escape puts the control back and commits nothing; a burst of wheel notches
// is one hold, released 250 ms after the last.
#include <QGuiApplication>
#include <QSignalSpy>
#include <cmath>
#include <cstdio>

#include "fader_taper.h"
#include "mix_hold_rig.h"
#include "register_types.h"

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

bool near(double a, double b, double eps = 1e-4) { return std::fabs(a - b) <= eps; }

constexpr std::uint8_t kVolume = model::kGroupVolume;

int pan_commits_one_setmix() {
    HoldRig r(4);
    CHECK(r.connect());
    const uint64_t rev = r.doc.revision();
    const int req = r.requests;
    QSignalSpy shown(&r.mixer, &MixModel::panHeld);
    r.mixer.beginPan(1);
    for (int i = 0; i < 240; ++i) r.mixer.panDrag(1, 0.5, 400, false);
    r.settle();
    // Heard 240 times, saved never, shown from the signal.
    CHECK(r.count(1, ParamId::Pan, Gesture::Touch) == 1);
    CHECK(r.count(1, ParamId::Pan, Gesture::Move) == 240);
    CHECK(r.doc.revision() == rev && r.requests == req);
    CHECK(near(r.session.stripPan(1), 0.0));
    CHECK(shown.count() == 240 && near(shown.last().at(2).toDouble(), 0.6));
    r.mixer.endPan(1);
    r.settle();
    CHECK(r.count(1, ParamId::Pan, Gesture::Release) == 1);
    CHECK(r.requests == req + 1 && r.doc.revision() == rev + 1);
    CHECK(near(r.session.stripPan(1), 0.6, 1e-3));
    CHECK(shown.last().at(1).toBool() == false);
    CHECK(r.refused.empty());
    return 0;
}

int pan_unchanged_sends_nothing() {
    HoldRig r(4);
    CHECK(r.connect());
    const int req = r.requests;
    r.mixer.beginPan(2);
    for (int i = 0; i < 20; ++i) r.mixer.panDrag(2, 10, 400, false);
    for (int i = 0; i < 20; ++i) r.mixer.panDrag(2, -10, 400, false);
    r.mixer.endPan(2);
    r.settle();
    CHECK(r.count(2, ParamId::Pan, Gesture::Move) > 0);
    CHECK(r.sent.back().gesture == Gesture::Release && near(r.sent.back().value, 0.0));
    CHECK(r.requests == req);
    return 0;
}

int written_pan_commits_nothing() {
    HoldRig r(4);
    CHECK(r.connect());
    TransportSnapshot rolling;
    rolling.state = TransportMode::Rolling;
    r.session.onTransport(rolling, true);
    for (const char* m : {"Write", "Touch", "Latch"}) {
        CHECK(r.mixer.setAutomationMode(1, m));
        r.settle();
        const int req = r.requests;
        r.mixer.beginPan(1);
        for (int i = 0; i < 10; ++i) r.mixer.panDrag(1, 5, 400, false);
        r.mixer.endPan(1);
        r.settle();
        CHECK(r.requests == req && near(r.session.stripPan(1), 0.0));
        CHECK(r.count(1, ParamId::Pan, Gesture::Move) > 0);
        r.sent.clear();
    }
    return 0;
}

int escape_puts_the_pan_back() {
    HoldRig r(4);
    CHECK(r.connect());
    const int req = r.requests;
    CHECK(!r.mixer.cancelHold());
    r.mixer.beginPan(1);
    r.mixer.panDrag(1, 50, 400, false);
    r.sent.clear();
    CHECK(r.mixer.cancelHold());
    CHECK(r.sent.size() == 2 && r.sent[0].gesture == Gesture::Move && near(r.sent[0].value, 0.0) &&
          r.sent[1].gesture == Gesture::Release);
    // The press goes on and the lift follows: nothing more, nothing saved.
    r.mixer.panDrag(1, 50, 400, false);
    r.mixer.endPan(1);
    r.settle();
    CHECK(r.sent.size() == 2 && r.requests == req && near(r.session.stripPan(1), 0.0));
    // The next press is a fresh hold.
    r.mixer.beginPan(1);
    r.mixer.panDrag(1, 50, 400, false);
    r.mixer.endPan(1);
    r.settle();
    CHECK(r.requests == req + 1 && r.session.stripPan(1) > 0.0);
    return 0;
}

// A group of three: the leader and its two members each get their own
// Touch, Moves and Release, and the document is saved once.
int group_follows_live() {
    HoldRig r(4);
    CHECK(r.connect());
    std::string why;
    CHECK(r.session.controller().group_tracks(0, 3, "Kit", kVolume, why));
    r.settle();
    // Track 1 starts apart: suspended, so the edit does not move its group.
    CHECK(r.session.controller().toggle_group_suspend(0, why));
    CHECK(r.session.controller().set_gain(1, -6.0f, why));
    CHECK(r.session.controller().toggle_group_suspend(0, why));
    r.settle();
    const uint64_t rev = r.doc.revision();
    const int req = r.requests;
    r.sent.clear();
    r.mixer.beginRide(0);
    for (int i = 0; i < 240; ++i) r.mixer.ride(0, -1, 2000, false);
    r.settle();
    const double up = r.mixer.rideGain();
    CHECK(up > 0.0);
    for (uint32_t t = 0; t < 3; ++t) {
        CHECK(r.count(t, ParamId::Gain, Gesture::Touch) == 1);
        CHECK(r.count(t, ParamId::Gain, Gesture::Move) > 100);
    }
    CHECK(r.count(3, ParamId::Gain, Gesture::Move) == 0);
    CHECK(r.count(0, ParamId::Gain, Gesture::Move) == r.count(1, ParamId::Gain, Gesture::Move));
    CHECK(r.doc.revision() == rev && r.requests == req);
    r.mixer.endRide(0);
    r.settle();
    for (uint32_t t = 0; t < 3; ++t) CHECK(r.count(t, ParamId::Gain, Gesture::Release) == 1);
    // One request for the whole group, the offsets kept.
    CHECK(r.requests == req + 1 && r.doc.revision() == rev + 1);
    CHECK(near(r.session.stripGain(0), up, 1e-3));
    CHECK(near(r.session.stripGain(1), -6.0 + up, 1e-3));
    CHECK(near(r.session.stripGain(2), up, 1e-3));
    return 0;
}

int fader_unchanged_sends_nothing() {
    HoldRig r(4);
    CHECK(r.connect());
    const int req = r.requests;
    r.mixer.beginRide(1);
    r.mixer.ride(1, -30, 400, false);
    r.mixer.ride(1, 30, 400, false);
    CHECK(near(r.mixer.rideGain(), 0.0));
    r.mixer.endRide(1);
    r.settle();
    CHECK(r.count(1, ParamId::Gain, Gesture::Move) == 2 && r.requests == req);
    return 0;
}

int escape_puts_the_group_back() {
    HoldRig r(4);
    CHECK(r.connect());
    std::string why;
    CHECK(r.session.controller().group_tracks(0, 3, "Kit", kVolume, why));
    r.settle();
    const int req = r.requests;
    r.mixer.beginRide(0);
    r.mixer.ride(0, -40, 400, false);
    r.sent.clear();
    CHECK(r.mixer.cancelHold());
    CHECK(r.mixer.rideTrack() == MixModel::kNoRide);
    for (uint32_t t = 0; t < 3; ++t) {
        CHECK(r.count(t, ParamId::Gain, Gesture::Move) == 1);
        CHECK(r.count(t, ParamId::Gain, Gesture::Release) == 1);
    }
    for (const auto& s : r.sent) {
        if (s.gesture == Gesture::Move) CHECK(near(s.value, fader_linear_gain(0.0f)));
    }
    r.mixer.ride(0, -40, 400, false);
    r.mixer.endRide(0);
    r.settle();
    CHECK(r.requests == req && near(r.session.stripGain(0), 0.0));
    return 0;
}

int wheel_burst_is_one_hold() {
    HoldRig r(4);
    CHECK(r.connect());
    uint64_t clock = 1000;
    r.mixer.setGlideClock([&clock] { return clock; });
    constexpr uint64_t ms = 1000000ull;
    const int req = r.requests;
    for (int i = 0; i < 6; ++i) {
        r.mixer.wheelPan(1, 4, 100, false);
        clock += 40 * ms;
        r.mixer.wheelTick();   // the timer firing early re-arms, it does not end
    }
    CHECK(r.requests == req && r.count(1, ParamId::Pan, Gesture::Touch) == 1);
    CHECK(r.count(1, ParamId::Pan, Gesture::Release) == 0);
    clock += 249 * ms - 40 * ms;
    r.mixer.wheelTick();
    CHECK(r.count(1, ParamId::Pan, Gesture::Release) == 0);
    clock += ms;
    r.mixer.wheelTick();
    r.settle();
    CHECK(r.count(1, ParamId::Pan, Gesture::Release) == 1);
    CHECK(r.requests == req + 1 && near(r.session.stripPan(1), 6 * 4 / 100.0 * 2, 1e-3));
    // A fader burst the same way, and a notch on another control ends the first.
    r.sent.clear();
    for (int i = 0; i < 5; ++i) r.mixer.wheelRide(2, -4, 200, false);
    r.mixer.wheelPan(3, 4, 100, false);
    CHECK(r.count(2, ParamId::Gain, Gesture::Release) == 1 && r.requests == req + 2);
    clock += 250 * ms;
    r.mixer.wheelTick();
    r.settle();
    CHECK(r.requests == req + 3 && r.session.stripGain(2) > 0.0);
    // The mouse's hold is not the wheel's to take.
    r.mixer.beginRide(0);
    r.sent.clear();
    r.mixer.wheelRide(0, -4, 200, false);
    r.mixer.wheelPan(0, 4, 100, false);
    CHECK(r.sent.empty());
    r.mixer.endRide(0);
    return 0;
}

int escape_key_reaches_the_hold() {
    HoldRig r(4);
    CHECK(r.connect());
    r.shell.setHoldCancel([&r]() { return r.mixer.cancelHold(); });
    r.mixer.beginPan(1);
    r.mixer.panDrag(1, 50, 400, false);
    const int req = r.requests;
    r.shell.routeChord(KeyChord{"escape", kModNone});
    CHECK(r.mixer.cancelHold() == false);   // already ended by the key
    r.mixer.endPan(1);
    r.settle();
    CHECK(r.requests == req && near(r.session.stripPan(1), 0.0));
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (pan_commits_one_setmix() != 0) return 1;
    if (pan_unchanged_sends_nothing() != 0) return 1;
    if (written_pan_commits_nothing() != 0) return 1;
    if (escape_puts_the_pan_back() != 0) return 1;
    if (group_follows_live() != 0) return 1;
    if (fader_unchanged_sends_nothing() != 0) return 1;
    if (escape_puts_the_group_back() != 0) return 1;
    if (wheel_burst_is_one_hold() != 0) return 1;
    if (escape_key_reaches_the_hold() != 0) return 1;
    std::printf("ui mix hold: all checks passed\n");
    return 0;
}
