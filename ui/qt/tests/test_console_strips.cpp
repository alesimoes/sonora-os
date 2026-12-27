// SPDX-License-Identifier: GPL-3.0-or-later
//
// The aux returns as console strips, over the fake engine: exclusive solo
// across tracks and returns, the modifier clicks, a typed pan, the wheel as
// one ride, and Touch automation (a ride the pass writes is not saved as the
// fader). The held peaks following the strips they were read on. And the
// Master strip's monitor switches, lit by the engine (ADR-0394).
#include <QGuiApplication>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "mix_hold_rig.h"
#include "strip_peaks_follow.h"

using namespace sonora;
using namespace sonora::ui;
using sonora::ui::testing::HoldRig;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

struct Rig : HoldRig {
    std::vector<api::Gesture> gestures;   // of every AuxGain sent

    Rig() : HoldRig(3) {
        sends.setLiveSender([this](bool aux, model::Id id, float linear) {
            if (!aux) return;
            engine.send_aux_gain(id, linear);
            gestures.push_back(api::Gesture::Move);
        });
        sends.setAuxToucher([this](model::Id id, float linear, api::Gesture g) {
            engine.send_aux_gain(id, linear, g);
            gestures.push_back(g);
        });
    }
    bool open(int buses) {
        if (!connect()) return false;
        for (int b = 0; b < buses; ++b) {
            sends.newBus();
            settle();
        }
        return sends.controller().bus_count() == buses;
    }
    AuxView aux(int bus) { return sends.controller().aux(bus); }
    void roll(bool on) {
        TransportSnapshot t;
        t.state = on ? TransportMode::Rolling : TransportMode::Stopped;
        session.onTransport(t, true);
    }
};

int exclusive_solo() {
    Rig r;
    CHECK(r.open(2));
    std::string why;
    CHECK(r.session.controller().toggle_solo(0, why));
    r.settle();
    r.sends.toggleAuxSolo(1);
    r.settle();
    // A track: everything else goes off, the returns too, in one operation.
    const int before = r.requests;
    CHECK(r.mixer.soloClick(2, Qt::ShiftModifier));
    r.settle();
    CHECK(r.requests == before + 1);
    CHECK(r.session.solos() == QList<bool>({false, false, true}));
    CHECK(!r.aux(0).solo && !r.aux(1).solo);
    // A return takes it from the track.
    r.sends.auxSoloClick(0, Qt::ShiftModifier);
    r.settle();
    CHECK(r.session.solos() == QList<bool>({false, false, false}));
    CHECK(r.aux(0).solo && !r.aux(1).solo);
    // The same click again: no solo left.
    r.sends.auxSoloClick(0, Qt::ShiftModifier);
    r.settle();
    CHECK(!r.aux(0).solo);
    CHECK(r.refused.empty());
    return 0;
}

int bus_clicks() {
    Rig r;
    CHECK(r.open(2));
    r.sends.auxMuteClick(0, Qt::NoModifier);
    r.settle();
    CHECK(r.aux(0).mute && !r.aux(1).mute);
    // Alt: every return to the clicked one's new state.
    r.sends.auxMuteClick(1, Qt::AltModifier);
    r.settle();
    CHECK(r.aux(0).mute && r.aux(1).mute);
    r.sends.auxSoloClick(1, Qt::AltModifier);
    r.settle();
    CHECK(r.aux(0).solo && r.aux(1).solo);
    // Ctrl changes nothing: a return is never muted by a solo.
    const int before = r.requests;
    r.sends.auxSoloClick(1, Qt::ControlModifier);
    r.settle();
    CHECK(r.requests == before && r.aux(1).solo);

    CHECK(r.sends.setAuxPanText(0, QStringLiteral("L30")));
    r.settle();
    CHECK(std::fabs(r.aux(0).pan + 0.30f) < 1e-3f);
    CHECK(!r.sends.setAuxPanText(0, QStringLiteral("hard left")));
    r.sends.resetAuxPan(0);
    r.settle();
    CHECK(r.aux(0).pan == 0.0f);
    return 0;
}

int wheel() {
    Rig r;
    CHECK(r.open(2));
    const int before = r.requests;
    for (int i = 0; i < 3; ++i) r.sends.wheelAuxRide(0, -4, 200, false);
    CHECK(r.requests == before);   // heard live, not saved yet
    CHECK(r.gestures == std::vector<api::Gesture>({api::Gesture::Touch, api::Gesture::Move,
                                                   api::Gesture::Move, api::Gesture::Move}));
    // Another strip's notch ends this burst: one SetBusMix for all three.
    r.sends.wheelAuxRide(1, -4, 200, false);
    r.settle();
    CHECK(r.requests == before + 1);
    CHECK(r.aux(0).gain_db > 0.2f);
    r.sends.endAuxWheel();
    r.settle();
    CHECK(r.requests == before + 2 && r.aux(1).gain_db > 0.0f);
    // A mouse hold is not the wheel's.
    r.sends.beginAuxRide(0);
    const std::size_t sent = r.gestures.size();
    r.sends.wheelAuxRide(0, -4, 200, false);
    CHECK(r.gestures.size() == sent);
    r.sends.endAuxRide(0);
    CHECK(r.gestures.back() == api::Gesture::Release);
    return 0;
}

int touch_automation() {
    Rig r;
    CHECK(r.open(1));
    CHECK(r.sends.auxes()[0].toMap()[QStringLiteral("automation")].toString() ==
          QStringLiteral("Read"));
    CHECK(!r.sends.setAuxAutomation(0, QStringLiteral("Latch")));
    CHECK(r.sends.setAuxAutomation(0, QStringLiteral("Touch")));
    r.settle();
    CHECK(r.aux(0).automation == model::AutomationMode::Touch);
    // Rolling: the lane takes the ride, the fader keeps its value.
    r.roll(true);
    int before = r.requests;
    r.sends.beginAuxRide(0);
    r.sends.auxFaderDrag(0, 40, 200, false);
    r.sends.endAuxRide(0);
    r.settle();
    CHECK(r.requests == before && r.aux(0).gain_db == 0.0f);
    CHECK(r.gestures.front() == api::Gesture::Touch && r.gestures.back() == api::Gesture::Release);
    // Stopped under the hand: the engine is put back by hand, nothing saved.
    r.sends.beginAuxRide(0);
    r.sends.auxFaderDrag(0, 40, 200, false);
    r.roll(false);
    r.sends.endAuxRide(0);
    r.settle();
    CHECK(r.requests == before && r.aux(0).gain_db == 0.0f);
    CHECK(r.gestures.back() == api::Gesture::Move);
    // Stopped: a ride is the fader's.
    r.sends.beginAuxRide(0);
    r.sends.auxFaderDrag(0, 40, 200, false);
    r.sends.endAuxRide(0);
    r.settle();
    CHECK(r.requests == before + 1 && r.aux(0).gain_db < -0.5f);

    // A lane plays as an offset on the fader, and the strip says the sum.
    const float base = r.aux(0).gain_db;
    const auto lane = [&r]() { return r.sends.auxLanes()[0].toMap(); };
    CHECK(!lane()[QStringLiteral("plays")].toBool());
    model::EditAutomation edit;
    edit.track = r.aux(0).id;
    edit.param = model::AutomationParam::Volume;
    edit.from = 0;
    edit.to = 48000;
    edit.points = {{0, -6.0f}};
    std::string why;
    CHECK(r.doc.submit(edit, why));
    r.settle();
    CHECK(lane()[QStringLiteral("plays")].toBool());
    CHECK(std::fabs(lane()[QStringLiteral("gainDb")].toFloat() - (base - 6.0f)) < 0.05f);
    CHECK(r.sends.setAuxAutomation(0, QStringLiteral("Off")));
    r.settle();
    CHECK(!lane()[QStringLiteral("plays")].toBool());
    return 0;
}

int peaks_follow_their_strips() {
    Rig r;
    CHECK(r.open(0));
    follow_strip_peaks(r.session, r.shell);
    StripPeaks& held = *r.shell.stripPeaks();
    r.shell.setMeterPoint(MeterPoint::Pre);
    r.fake.script_peak(0, 0.5f);
    r.fake.script_peak(1, 0.25f);
    r.fake.publish();
    r.settle();
    held.clearAll();   // what the fake played before the script
    r.fake.publish();
    r.settle();
    CHECK(held.text(StripPeaks::Track, 0) == QStringLiteral("-6.0"));
    r.fake.script_peak(0, 0.0f);
    r.fake.script_peak(1, 0.0f);
    r.fake.publish();
    r.settle();
    CHECK(held.text(StripPeaks::Track, 0) == QStringLiteral("-6.0"));
    // Track 2 moves to track 1's place: neither number is its strip's now.
    std::vector<model::Id> order;
    for (const auto& t : r.doc.snapshot().edit->tracks) order.push_back(t->id);
    std::swap(order[0], order[1]);
    std::string why;
    CHECK(r.doc.submit(model::ReorderTracks{order}, why));
    r.settle();
    CHECK(held.text(StripPeaks::Track, 0) == QStringLiteral("-inf"));
    CHECK(held.text(StripPeaks::Track, 1) == QStringLiteral("-inf"));
    return 0;
}

int monitor_section() {
    Rig r;
    CHECK(r.open(0));
    const auto lit = [&r]() {
        return std::vector<bool>{r.shell.monitorMute(), r.shell.monitorDim(), r.shell.monitorMono(),
                                 r.shell.lowLatency()};
    };
    CHECK(lit() == std::vector<bool>({false, false, false, false}));
    const char* const ids[] = {"monitor.toggle_mute", "monitor.toggle_dim", "monitor.toggle_mono",
                               "monitor.toggle_low_latency"};
    for (std::size_t i = 0; i < 4; ++i) {
        CHECK(r.shell.implemented(QString::fromLatin1(ids[i])));
        r.shell.invoke(QString::fromLatin1(ids[i]), -1);
        r.fake.publish();
        r.settle();
        std::vector<bool> want(4, false);
        want[i] = true;
        CHECK(lit() == want);   // that one, and no other
        r.shell.invoke(QString::fromLatin1(ids[i]), -1);
        r.fake.publish();
        r.settle();
        CHECK(lit() == std::vector<bool>({false, false, false, false}));
    }
    CHECK(r.requests == 0);   // no session edit, so nothing to save or undo
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    int failed = 0;
    failed += exclusive_solo();
    failed += bus_clicks();
    failed += wheel();
    failed += touch_automation();
    failed += peaks_follow_their_strips();
    failed += monitor_section();
    std::printf("console strips: %s\n", failed == 0 ? "ok" : "FAILED");
    return failed == 0 ? 0 : 1;
}
