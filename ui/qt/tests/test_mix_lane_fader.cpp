// SPDX-License-Identifier: GPL-3.0-or-later
//
// A fader whose volume lane plays (Read, Touch or Latch with points): it
// shows the lane at the playhead, a hand in Read is refused with the way out
// and changes nothing, a Touch or Latch ride starts where the level is, and
// Read is lit apart from Off. Both windows.
#include <QColor>
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QSignalSpy>
#include <QTest>
#include <cmath>
#include <cstdio>

#include "fader_taper.h"
#include "mix_hold_rig.h"
#include "register_types.h"
#include "theme.h"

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

bool near(double a, double b, double eps = 1e-3) { return std::fabs(a - b) <= eps; }

// Track 0: a volume lane from -10 dB at 0 to -20 dB at one second.
bool add_lane(HoldRig& r) {
    model::EditAutomation lane;
    lane.track = r.doc.snapshot().edit->tracks[0]->id;
    lane.param = model::AutomationParam::Volume;
    lane.from = 0;
    lane.to = model::kMaxInteger;
    lane.points = {{0, -10.0f}, {48000, -20.0f}};
    std::string why;
    const bool ok = r.doc.submit(lane, why);
    r.settle();
    return ok;
}

void transport(HoldRig& r, bool rolling, uint64_t playhead) {
    TransportSnapshot t;
    t.state = rolling ? TransportMode::Rolling : TransportMode::Stopped;
    t.playhead_frames = playhead;
    r.session.onTransport(t, true);
}

int read_follows_the_lane_and_refuses_the_hand() {
    HoldRig r(4);
    CHECK(r.connect());
    CHECK(r.mixer.faderLanes().value(0) == false);
    CHECK(add_lane(r));
    CHECK(r.session.automationModes()[0] == "Read");
    CHECK(r.mixer.faderLanes()[0] && !r.mixer.faderLanes()[1]);
    CHECK(near(r.mixer.faderLaneGains()[0], -10.0));
    QSignalSpy moved(&r.mixer, &MixModel::faderLanesChanged);
    transport(r, true, 24000);
    CHECK(moved.count() == 1 && near(r.mixer.faderLaneGains()[0], -15.0));
    transport(r, false, 24000);
    CHECK(near(r.mixer.faderLaneGains()[0], -10.0));

    QSignalSpy said(&r.session, &SessionModel::refused);
    const int req = r.requests;
    r.sent.clear();
    r.mixer.beginRide(0);
    r.mixer.ride(0, -40, 200, false);
    r.mixer.endRide(0);
    r.settle();
    CHECK(r.mixer.rideTrack() == MixModel::kNoRide && said.count() == 1);
    const QString why = said.last().at(0).toString();
    CHECK(why.contains("automation") && why.contains("Off") && why.contains("Trim"));
    r.mixer.wheelRide(0, -4, 200, false);
    CHECK(!r.mixer.setGainText(0, "-3"));
    CHECK(r.mixer.refuseFaderEdit(0));
    r.settle();
    CHECK(r.sent.empty() && r.requests == req && near(r.session.stripGain(0), 0.0));
    CHECK(said.count() == 4);

    // A track with no lane rides as ever.
    r.mixer.beginRide(1);
    r.mixer.ride(1, 40, 200, false);
    r.mixer.endRide(1);
    r.settle();
    CHECK(r.session.stripGain(1) < 0.0 && said.count() == 4);

    // Off and Trim give the fader back.
    for (const char* m : {"Off", "Trim"}) {
        CHECK(r.mixer.setAutomationMode(0, m));
        r.settle();
        CHECK(!r.mixer.faderLanes()[0] && !r.mixer.refuseFaderEdit(0));
    }
    return 0;
}

int touch_and_latch_start_at_the_lane() {
    HoldRig r(4);
    CHECK(r.connect());
    CHECK(add_lane(r));
    for (const char* m : {"Touch", "Latch"}) {
        CHECK(r.mixer.setAutomationMode(0, m));
        r.settle();
        transport(r, true, 24000);
        const int req = r.requests;
        r.sent.clear();
        r.mixer.beginRide(0);
        CHECK(r.sent.size() == 1 && r.sent[0].gesture == Gesture::Touch &&
              near(r.sent[0].value, fader_linear_gain(-15.0f)));
        r.mixer.ride(0, -20, 200, false);
        const qreal ridden = r.mixer.rideGain();
        CHECK(ridden > -15.0);
        r.mixer.endRide(0);
        r.settle();
        CHECK(r.requests == req && r.count(0, ParamId::Gain, Gesture::Release) == 1);
        // Touch returns to the lane; Latch plays the ride until the stop.
        const bool latch = QLatin1String(m) == QLatin1String("Latch");
        CHECK(near(r.mixer.faderLaneGains()[0], latch ? ridden : -15.0));
        transport(r, false, 24000);
        CHECK(near(r.mixer.faderLaneGains()[0], -10.0));
    }
    return 0;
}

// A ride that began at the lane's -10 dB must not be saved as a static: the
// group would follow by its difference from the old static and the peer
// would jump. Stopped, or stopped before the release, nothing is saved.
int unwritten_ride_over_a_lane_saves_nothing() {
    HoldRig r(4);
    CHECK(r.connect());
    std::string why;
    CHECK(r.session.controller().group_tracks(0, 2, "Pair", model::kGroupVolume, why));
    r.settle();
    CHECK(add_lane(r));
    CHECK(r.mixer.setAutomationMode(0, "Touch"));
    r.settle();
    QSignalSpy said(&r.session, &SessionModel::refused);
    const int req = r.requests;
    const auto last_release = [&r](uint32_t track) {
        float value = -1.0f;
        for (const HoldRig::Sent& s : r.sent) {
            if (s.track == track && s.gesture == Gesture::Release) value = s.value;
        }
        return value;
    };
    const auto nothing_saved = [&r, req]() {
        return r.requests == req && near(r.session.stripGain(0), 0.0) &&
               near(r.session.stripGain(1), 0.0);
    };

    r.sent.clear();
    r.mixer.beginRide(0);
    r.mixer.ride(0, -10, 200, false);
    r.mixer.endRide(0);
    r.settle();
    CHECK(nothing_saved() && said.count() == 1);
    CHECK(said.last().at(0).toString().contains("nothing was saved"));
    CHECK(near(last_release(0), 1.0) && near(last_release(1), 1.0));

    // Written while rolling, then stopped under the hand: the lane has it.
    transport(r, true, 24000);
    r.sent.clear();
    r.mixer.beginRide(0);
    r.mixer.ride(0, -10, 200, false);
    transport(r, false, 24000);
    r.mixer.endRide(0);
    r.settle();
    CHECK(nothing_saved() && said.count() == 1);
    CHECK(near(last_release(1), 1.0));
    return 0;
}

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems()) {
        if (QQuickItem* f = named(c, name)) return f;
    }
    return nullptr;
}

QColor border_of(QQuickItem* item) {
    QObject* border = item->property("border").value<QObject*>();
    return border != nullptr ? border->property("color").value<QColor>() : QColor();
}

int both_windows_say_it() {
    HoldRig r(4);
    CHECK(r.connect());
    CHECK(add_lane(r));
    QQuickView view;
    view.resize(1280, 720);
    view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&r.shell)},
                               {QStringLiteral("session"), QVariant::fromValue(&r.session)},
                               {QStringLiteral("mixer"), QVariant::fromValue(&r.mixer)}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
    for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
    CHECK(view.status() == QQuickView::Ready);
    r.session.setWindow(QStringLiteral("mix"));
    view.show();
    CHECK(QTest::qWaitForWindowExposed(&view));
    QQuickItem* root = view.rootObject();
    const QColor green = QColor::fromRgba(theme::kAutomationRead);

    QQuickItem* face = named(root, QStringLiteral("autoMode0Face"));
    CHECK(face != nullptr && face->property("active").toBool());
    CHECK(face->property("activeColour").value<QColor>() == green);
    QQuickItem* zone = named(root, QStringLiteral("faderZone0"));
    CHECK(zone != nullptr);
    QQuickItem* cap = named(zone, QStringLiteral("faderCap"));
    CHECK(cap != nullptr && border_of(cap) == green);
    QQuickItem* caption = named(root, QStringLiteral("autoCaption0"));
    CHECK(caption != nullptr && caption->isVisible());
    QQuickItem* value = named(root, QStringLiteral("gainValue0"));
    CHECK(value != nullptr && value->property("text").toString() == r.session.gainText(-10.0));
    const qreal at_start = cap->y();
    transport(r, true, 48000);
    CHECK(cap->y() > at_start);
    transport(r, false, 48000);

    QSignalSpy said(&r.session, &SessionModel::refused);
    QQuickItem* fader = named(root, QStringLiteral("fader0"));
    CHECK(fader != nullptr);
    const QPoint from =
        fader->mapToScene(QPointF(fader->width() / 2, fader->height() / 2)).toPoint();
    QTest::mousePress(&view, Qt::LeftButton, {}, from);
    QTest::mouseMove(&view, from - QPoint(0, 30));
    QTest::mouseRelease(&view, Qt::LeftButton, {}, from - QPoint(0, 30));
    r.settle();
    CHECK(said.count() == 1 && near(r.session.stripGain(0), 0.0));

    r.session.setWindow(QStringLiteral("edit"));
    QQuickItem* mini = named(root, QStringLiteral("headerFader0"));
    CHECK(mini != nullptr && near(mini->property("db").toDouble(), -10.0));
    QQuickItem* gain = named(root, QStringLiteral("headerGain0"));
    CHECK(gain != nullptr && gain->property("text").toString() == r.session.gainText(-10.0));
    CHECK(gain->property("color").value<QColor>() == green);

    CHECK(r.mixer.setAutomationMode(0, "Off"));
    r.settle();
    r.session.setWindow(QStringLiteral("mix"));
    face = named(root, QStringLiteral("autoMode0Face"));
    CHECK(face != nullptr && !face->property("active").toBool());
    caption = named(root, QStringLiteral("autoCaption0"));
    CHECK(caption == nullptr || !caption->isVisible());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (read_follows_the_lane_and_refuses_the_hand() != 0) return 1;
    if (touch_and_latch_start_at_the_lane() != 0) return 1;
    if (unwritten_ride_over_a_lane_saves_nothing() != 0) return 1;
    if (both_windows_say_it() != 0) return 1;
    std::printf("ui mix lane fader: all checks passed\n");
    return 0;
}
