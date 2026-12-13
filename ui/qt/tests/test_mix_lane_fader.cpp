// SPDX-License-Identifier: GPL-3.0-or-later
//
// A fader under a volume lane (ADR-0373): the lane is an offset on it, so
// the fader is the base in every mode. The strip shows the effective level
// (base plus the lane's offset at the playhead) as a tick and a readout and
// never moves its cap with the lane; a hand in Read edits the base and the
// level follows; a Touch, Latch or Trim ride while rolling starts at the
// base, sends Gain, and saves no static. Read is lit apart from Off. Both
// windows.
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

// Track 0: a volume lane from -10 dB at 0 to -20 dB at one second, offsets on
// its 0 dB fader.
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

int read_shows_the_level_and_the_hand_moves_the_base() {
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

    // Stopped in Read the hand edits the base, and the level moves with it.
    QSignalSpy said(&r.session, &SessionModel::refused);
    CHECK(r.mixer.setGainText(0, "-3"));
    r.settle();
    CHECK(near(r.session.stripGain(0), -3.0) && near(r.mixer.faderLaneGains()[0], -13.0));
    r.mixer.beginRide(0);
    CHECK(near(r.mixer.rideGain(), -3.0));
    r.mixer.ride(0, 40, 200, false);
    r.mixer.endRide(0);
    r.settle();
    CHECK(r.session.stripGain(0) < -3.0 && said.count() == 0);
    CHECK(near(r.mixer.faderLaneGains()[0], r.session.stripGain(0) - 10.0));

    // A fader at its floor is silence whatever the offset (ADR-0373 §6).
    std::string why;
    CHECK(r.session.controller().set_gain(0, model::kMinGainDb, why));
    r.settle();
    CHECK(r.mixer.faderLanes()[0] && r.mixer.faderLaneGains()[0] == model::kMinGainDb);

    // Off: the lane is not heard, so no level is shown apart from the fader.
    CHECK(r.mixer.setAutomationMode(0, "Off"));
    r.settle();
    CHECK(!r.mixer.faderLanes()[0]);
    return 0;
}

int rides_that_write_start_at_the_base() {
    HoldRig r(4);
    CHECK(r.connect());
    CHECK(add_lane(r));
    for (const char* m : {"Touch", "Latch", "Write", "Trim", "Write/Trim"}) {
        CHECK(r.mixer.setAutomationMode(0, m));
        r.settle();
        transport(r, true, 24000);
        const int req = r.requests;
        r.sent.clear();
        r.mixer.beginRide(0);
        CHECK(r.sent.size() == 1 && r.sent[0].gesture == Gesture::Touch &&
              r.sent[0].param == ParamId::Gain && near(r.sent[0].value, fader_linear_gain(0.0f)));
        r.mixer.ride(0, -20, 200, false);
        CHECK(r.mixer.rideGain() > 0.0);
        r.mixer.endRide(0);
        r.settle();
        // The pass writes the movement into the lane; the base stays.
        CHECK(r.requests == req && r.count(0, ParamId::Gain, Gesture::Release) == 1);
        CHECK(r.count(0, ParamId::VolumeTrim, Gesture::Release) == 0);
        CHECK(near(r.session.stripGain(0), 0.0));
        CHECK(near(r.mixer.faderLaneGains()[0], -15.0));
        transport(r, false, 24000);
    }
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
    // Playback moves the effective tick, never the cap.
    QQuickItem* tick = named(root, QStringLiteral("effectiveTick0"));
    CHECK(tick != nullptr && tick->isVisible());
    const qreal cap_at = cap->y();
    const qreal tick_at = tick->y();
    transport(r, true, 48000);
    CHECK(cap->y() == cap_at && tick->y() > tick_at);
    transport(r, false, 48000);

    // A drag in Read moves the base.
    QSignalSpy said(&r.session, &SessionModel::refused);
    QQuickItem* fader = named(root, QStringLiteral("fader0"));
    CHECK(fader != nullptr);
    const QPoint from =
        fader->mapToScene(QPointF(fader->width() / 2, fader->height() / 2)).toPoint();
    QTest::mousePress(&view, Qt::LeftButton, {}, from);
    QTest::mouseMove(&view, from + QPoint(0, 30));
    QTest::mouseRelease(&view, Qt::LeftButton, {}, from + QPoint(0, 30));
    r.settle();
    CHECK(said.count() == 0 && r.session.stripGain(0) < 0.0);
    const double base = r.session.stripGain(0);

    r.session.setWindow(QStringLiteral("edit"));
    QQuickItem* mini = named(root, QStringLiteral("headerFader0"));
    CHECK(mini != nullptr && near(mini->property("db").toDouble(), base));
    QQuickItem* gain = named(root, QStringLiteral("headerGain0"));
    CHECK(gain != nullptr &&
          gain->property("text").toString() == r.session.gainText(r.mixer.faderLaneGains()[0]));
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
    if (read_shows_the_level_and_the_hand_moves_the_base() != 0) return 1;
    if (rides_that_write_start_at_the_base() != 0) return 1;
    if (both_windows_say_it() != 0) return 1;
    std::printf("ui mix lane fader: all checks passed\n");
    return 0;
}
