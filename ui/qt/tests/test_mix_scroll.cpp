// SPDX-License-Identifier: GPL-3.0-or-later
//
// Scrolling the Mix window (a 35-track import overflows it sideways):
//
//   - the wheel, Shift+wheel, a touchpad's pixel deltas and a sideways wheel
//     move the strips, with the pointer over a strip as well as beside it;
//   - the bar under the strips is a control, not a picture: dragging its
//     thumb and clicking its track move the strips;
//   - the Master stays where it is while they move;
//   - a window shorter than a strip needs scrolls up and down, the Master
//     staying put.
#include <QGuiApplication>
#include <QPoint>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>
#include <QTest>
#include <QWheelEvent>
#include <cmath>
#include <cstdio>

#include "control_adapter.h"
#include "insert_model.h"
#include "key_router.h"
#include "mix_model.h"
#include "peak_source.h"
#include "register_types.h"
#include "replica_document.h"
#include "send_model.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
#include "sonora/model/operations.h"
#include "theme.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

struct Rig {
    api::testing::FakeEngine fake;
    ControlAdapter engine{fake};
    ReplicaDocument doc;
    SyntheticPeakSource peaks{48000, 120.0};
    SessionModel session{doc, peaks, true};
    KeyRouter router{KeyMap::built_in_default(), api::testing::FakeEngine::engine_commands(),
                     [this](const std::string& c, const CommandContext& ctx) {
                         return engine.send(c, ctx);
                     }};
    ShellModel shell{engine, router};
    InsertModel inserts{doc, session};
    SendModel sends{doc, session};
    MixModel mixer;
    QTemporaryDir dir;

    static api::testing::FakeEngine::Config config(int tracks) {
        api::testing::FakeEngine::Config c;
        c.tracks = static_cast<uint32_t>(tracks);
        return c;
    }

    explicit Rig(int tracks)
        : fake(config(tracks)),
          doc([this](const api::ModelRequest& r) { return engine.submitModel(r); },
              make_empty_session(static_cast<uint32_t>(tracks), 48000)),
          mixer(session, MixModel::GainSender(), []() { return 0u; }, true) {
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u,
                                   const std::vector<api::CommandReply>& r) {
            if (doc.receive(u, r)) session.documentUpdated();
        });
        session.setSessionsDir(dir.path());
        session.installCommands(router.local());
        router.prepare({});
    }
    bool connect() {
        std::string error;
        if (!engine.connect(error)) return false;
        settle();
        return doc.synced();
    }
    void settle() {
        for (int i = 0; i < 8; ++i) shell.tick();
    }
    bool save(std::string& why) {
        // Save asks the engine for the plugins' state and writes on its reply.
        if (!session.saveSession(why)) return false;
        settle();
        return !session.saveWaiting();
    }
};

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems()) {
        if (QQuickItem* f = named(c, name)) return f;
    }
    return nullptr;
}

// The Mix window of `r`, its root item sized `w` x `h`; null if it did not
// load.
QQuickItem* show_mix(Rig& r, QQuickView& view, int w, int h) {
    // The offscreen screen is smaller than the reference, and a window is
    // clamped to it, so the root item is sized instead: layout is its own.
    view.setResizeMode(QQuickView::SizeViewToRootObject);
    view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&r.shell)},
                               {QStringLiteral("session"), QVariant::fromValue(&r.session)},
                               {QStringLiteral("inserts"), QVariant::fromValue(&r.inserts)},
                               {QStringLiteral("sends"), QVariant::fromValue(&r.sends)},
                               {QStringLiteral("mixer"), QVariant::fromValue(&r.mixer)}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
    for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
    if (view.status() != QQuickView::Ready) return nullptr;
    r.session.setWindow(QStringLiteral("mix"));
    view.show();
    if (!QTest::qWaitForWindowExposed(&view)) return nullptr;
    r.settle();
    QTest::qWait(50);
    QQuickItem* root = view.rootObject();
    root->setSize(QSizeF(w, h));
    QTest::qWait(50);
    return root;
}

void wheel(QQuickView& view, QPointF at, QPoint angle, QPoint pixel, Qt::KeyboardModifiers mods) {
    QWheelEvent e(at, view.mapToGlobal(at.toPoint()), pixel, angle, Qt::NoButton, mods,
                  Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(&view, &e);
    QTest::qWait(10);
}

QPointF scene_centre(QQuickItem* item) {
    return item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
}

int scroll() {
    Rig r(35);
    CHECK(r.connect());
    QQuickView view;
    QQuickItem* root = show_mix(r, view, 1280, 720);
    CHECK(root != nullptr);
    QQuickItem* flick = named(root, QStringLiteral("mixStrips"));
    CHECK(flick != nullptr);
    const auto x = [&]() { return flick->property("contentX").toDouble(); };
    const double maxX = flick->property("contentWidth").toDouble() - flick->width();
    CHECK(maxX > 0);
    QQuickItem* master = named(root, QStringLiteral("busFaderZone"))->parentItem();
    const QPointF masterAt = master->mapToScene(QPointF(0, 0));
    QQuickItem* strip = named(root, QStringLiteral("faderZone5"))->parentItem();
    // Empty ground: the gap between two strips.
    const auto gap = [&]() { return strip->mapToScene(QPointF(strip->width() + 1, 100)); };

    wheel(view, gap(), QPoint(0, -120), QPoint(), Qt::NoModifier);
    CHECK(x() > 0);
    wheel(view, gap(), QPoint(0, 120), QPoint(), Qt::NoModifier);
    CHECK(x() == 0);
    // Shift+wheel, as Qt hands it over: a sideways delta.
    wheel(view, gap(), QPoint(-120, 0), QPoint(), Qt::ShiftModifier);
    CHECK(x() > 0);
    flick->setProperty("contentX", 0.0);
    // And as a plain vertical delta with Shift held.
    wheel(view, gap(), QPoint(0, -120), QPoint(), Qt::ShiftModifier);
    CHECK(x() > 0);
    flick->setProperty("contentX", 0.0);
    // A touchpad sends pixel deltas, with an angle delta of its own.
    wheel(view, gap(), QPoint(0, -15), QPoint(0, -40), Qt::NoModifier);
    CHECK(std::fabs(x() - 40) < 1.0);
    flick->setProperty("contentX", 0.0);
    // At the end it stops at the end: the last strip's gap, 50 px short of it.
    QQuickItem* lastStrip = named(root, QStringLiteral("faderZone33"))->parentItem();
    flick->setProperty("contentX", maxX - 50);
    QTest::qWait(20);
    wheel(view, lastStrip->mapToScene(QPointF(lastStrip->width() + 1, 100)), QPoint(0, -120),
          QPoint(), Qt::NoModifier);
    CHECK(std::fabs(x() - maxX) < 0.5);
    flick->setProperty("contentX", 0.0);

    QQuickItem* thumb = named(root, QStringLiteral("stripsScrollBar"));
    QQuickItem* track = named(root, QStringLiteral("stripsScrollTrack"));
    CHECK(thumb != nullptr && track != nullptr && thumb->isVisible());
    CHECK(track->height() >= 6 && track->height() <= 8);
    const QPoint t0 = scene_centre(thumb).toPoint();
    QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, t0);
    QTest::mouseMove(&view, t0 + QPoint(100, 0));
    QTest::mouseMove(&view, t0 + QPoint(200, 0));
    QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, t0 + QPoint(200, 0));
    QTest::qWait(20);
    const double ratio = maxX / (track->width() - thumb->width());
    CHECK(std::fabs(x() - 200 * ratio) < 3.0);
    // Dragged past the far end it stops at the end.
    const QPoint t1 = scene_centre(thumb).toPoint();
    QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, t1);
    QTest::mouseMove(&view, QPoint(1275, t1.y()));
    QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, QPoint(1275, t1.y()));
    CHECK(std::fabs(x() - maxX) < 0.5);
    // A click on the track beyond the thumb pages.
    flick->setProperty("contentX", 0.0);
    QTest::qWait(20);
    const QPointF tr = track->mapToScene(QPointF(track->width() - 4, track->height() / 2));
    QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, tr.toPoint());
    CHECK(x() > 0);

    // Middle button, press and drag: the view pans with the pointer.
    flick->setProperty("contentX", 0.0);
    QTest::qWait(20);
    const QPoint m0 = gap().toPoint();
    QTest::mousePress(&view, Qt::MiddleButton, Qt::NoModifier, m0);
    QTest::mouseMove(&view, m0 - QPoint(60, 0));
    QTest::mouseMove(&view, m0 - QPoint(150, 0));
    QTest::mouseRelease(&view, Qt::MiddleButton, Qt::NoModifier, m0 - QPoint(150, 0));
    QTest::qWait(20);
    CHECK(x() > 100 && x() < 160);
    flick->setProperty("contentX", 0.0);

    CHECK(master->mapToScene(QPointF(0, 0)) == masterAt);
    return 0;
}

// The wheel over a control changes the control, and the window stays.
int wheel_on_controls() {
    Rig r(35);
    CHECK(r.connect());
    QQuickView view;
    QQuickItem* root = show_mix(r, view, 1280, 720);
    CHECK(root != nullptr);
    QQuickItem* flick = named(root, QStringLiteral("mixStrips"));
    const auto list = [&](const char* name) -> QVariantList {
        QVariantList out;
        for (qreal v : (std::string(name) == "pans" ? r.session.pans() : r.session.gains())) out << v;
        return out;
    };
    QQuickItem* pan = named(root, QStringLiteral("panArea0"));
    QQuickItem* fader = named(root, QStringLiteral("fader0"));
    CHECK(pan != nullptr && fader != nullptr);
    const double pan0 = list("pans").value(0).toDouble();
    wheel(view, scene_centre(pan), QPoint(0, 120), QPoint(), Qt::NoModifier);
    r.settle();
    CHECK(list("pans").value(0).toDouble() != pan0);
    CHECK(flick->property("contentX").toDouble() == 0.0);
    const double gain0 = list("gains").value(0).toDouble();
    wheel(view, scene_centre(fader), QPoint(0, 120), QPoint(), Qt::NoModifier);
    r.settle();
    CHECK(list("gains").value(0).toDouble() != gain0);
    CHECK(flick->property("contentX").toDouble() == 0.0);
    // Over a button too: nothing scrolls.
    QQuickItem* mute = named(root, QStringLiteral("mute0"));
    if (mute != nullptr) {
        wheel(view, scene_centre(mute), QPoint(0, -120), QPoint(), Qt::NoModifier);
        CHECK(flick->property("contentX").toDouble() == 0.0);
    }
    return 0;
}

int short_window() {
    Rig r(35);
    CHECK(r.connect());
    QQuickView view;
    QQuickItem* root = show_mix(r, view, 1280, 400);
    CHECK(root != nullptr);
    QQuickItem* flick = named(root, QStringLiteral("mixStrips"));
    CHECK(flick->property("contentHeight").toDouble() > flick->height() + 1);
    QQuickItem* master = named(root, QStringLiteral("busFaderZone"))->parentItem();
    const QPointF masterAt = master->mapToScene(QPointF(0, 0));
    QQuickItem* strip = named(root, QStringLiteral("faderZone0"))->parentItem();
    const QPointF over = strip->mapToScene(QPointF(strip->width() / 2, 4));
    // Ctrl+wheel moves the strips up and down, where a plain wheel moves them
    // sideways.
    wheel(view, over, QPoint(0, -120), QPoint(), Qt::ControlModifier);
    CHECK(flick->property("contentY").toDouble() > 0);
    CHECK(master->mapToScene(QPointF(0, 0)) == masterAt);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (scroll() != 0) return 1;
    if (wheel_on_controls() != 0) return 1;
    if (short_window() != 0) return 1;
    std::printf("ui mix scroll: all checks passed\n");
    return 0;
}
