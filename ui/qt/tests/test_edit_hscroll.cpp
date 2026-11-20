// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Edit timeline's horizontal view (ADR-0300): the frames the scroll bar
// reads, scrollToFrame and panBy.
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>
#include <QTest>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "control_adapter.h"
#include "insert_model.h"
#include "mix_model.h"
#include "send_model.h"
#include "key_router.h"
#include "peak_source.h"
#include "register_types.h"
#include "replica_document.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
#include "sonora/model/operations.h"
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
};

int model_frames() {
    Rig r(2);
    CHECK(r.connect());
    SessionModel& s = r.session;
    s.setViewport(1000, 400);
    const double span = s.viewSpanFrames();
    CHECK(span > 0);
    CHECK(s.viewStartFrames() == 0);
    CHECK(s.viewContentFrames() >= s.viewStartFrames() + span);

    s.scrollToFrame(-5);
    CHECK(s.viewStartFrames() == 0);

    int notified = 0;
    QObject::connect(&s, &SessionModel::hscrollChanged, [&] { ++notified; });
    s.scrollToFrame(5000);
    CHECK(s.viewStartFrames() == 5000);
    CHECK(notified > 0);
    // Far past the end: no upper clamp, and the content grows with it.
    s.scrollToFrame(1e9);
    CHECK(s.viewStartFrames() == 1e9);
    CHECK(s.viewContentFrames() >= 1e9 + span);
    s.scrollToFrame(0);

    const double fpp = span / 1000;
    s.panBy(150, 0);
    CHECK(std::fabs(s.viewStartFrames() - 150 * fpp) < 1e-6);
    s.panBy(-1000, 0);
    CHECK(s.viewStartFrames() == 0);
    return 0;
}

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems()) {
        if (QQuickItem* f = named(c, name)) return f;
    }
    return nullptr;
}

QPointF scene_centre(QQuickItem* item) {
    return item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
}

// The Edit window of `r`, its root item sized `w` x `h`; null if it did not
// load.
QQuickItem* show_edit(Rig& r, QQuickView& view, int w, int h) {
    view.setResizeMode(QQuickView::SizeViewToRootObject);
    view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&r.shell)},
                               {QStringLiteral("session"), QVariant::fromValue(&r.session)},
                               {QStringLiteral("inserts"), QVariant::fromValue(&r.inserts)},
                               {QStringLiteral("sends"), QVariant::fromValue(&r.sends)},
                               {QStringLiteral("mixer"), QVariant::fromValue(&r.mixer)}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
    for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
    if (view.status() != QQuickView::Ready) return nullptr;
    r.session.setWindow(QStringLiteral("edit"));
    view.show();
    if (!QTest::qWaitForWindowExposed(&view)) return nullptr;
    r.settle();
    QTest::qWait(50);
    QQuickItem* root = view.rootObject();
    root->setSize(QSizeF(w, h));
    QTest::qWait(50);
    return root;
}

void wheel(QQuickView& view, QPointF at, QPoint angle, Qt::KeyboardModifiers mods) {
    QWheelEvent e(at, view.mapToGlobal(at.toPoint()), QPoint(), angle, Qt::NoButton, mods,
                  Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(&view, &e);
    QTest::qWait(10);
}

// The bar, the thumb and the track, and the pan, in the real window.
int bar_and_pan() {
    Rig r(3);
    CHECK(r.connect());
    QQuickView view;
    QQuickItem* root = show_edit(r, view, 1280, 720);
    CHECK(root != nullptr);
    SessionModel& s = r.session;
    QQuickItem* bar = named(root, QStringLiteral("editHScrollBar"));
    QQuickItem* thumb = named(root, QStringLiteral("editHScrollThumb"));
    QQuickItem* timeline = named(root, QStringLiteral("timeline"));
    QQuickItem* header = named(root, QStringLiteral("trackHeader0"));
    CHECK(bar != nullptr && thumb != nullptr && timeline != nullptr && header != nullptr);
    CHECK(s.viewSpanFrames() > 0);

    // (1) Visible while the session is longer than the view; the thumb is
    // the view's share of the track and the bar sits under the timeline.
    CHECK(bar->isVisible());
    CHECK(std::fabs(bar->width() - timeline->width()) < 1.0);
    CHECK(std::fabs(bar->mapToScene(QPointF(0, 0)).x() - timeline->mapToScene(QPointF(0, 0)).x()) < 1.0);
    CHECK(bar->mapToScene(QPointF(0, 0)).y() >= timeline->mapToScene(QPointF(0, timeline->height())).y() - 1.0);
    const auto share = [&]() { return s.viewSpanFrames() / s.viewContentFrames(); };
    CHECK(std::fabs(thumb->width() - bar->width() * share()) < 2.0);

    // (2) Zooming in narrows the thumb.
    const double wide = thumb->width();
    wheel(view, scene_centre(timeline), QPoint(0, 120), Qt::ControlModifier);
    wheel(view, scene_centre(timeline), QPoint(0, 120), Qt::ControlModifier);
    CHECK(thumb->width() < wide - 1.0);
    CHECK(std::fabs(thumb->width() - std::max(24.0, bar->width() * share())) < 2.0);
    s.scrollToFrame(0);
    QTest::qWait(20);

    // (3) Dragging the thumb 100 px scrolls 100/room of the way.
    const double room = bar->width() - thumb->width();
    const double maxStart = s.viewContentFrames() - s.viewSpanFrames();
    const QPoint t0 = scene_centre(thumb).toPoint();
    QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, t0);
    for (int i = 1; i <= 10; ++i) QTest::mouseMove(&view, t0 + QPoint(i * 10, 0));
    QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, t0 + QPoint(100, 0));
    QTest::qWait(20);
    CHECK(std::fabs(s.viewStartFrames() - 100.0 / room * maxStart) < maxStart * 0.01);
    CHECK(thumb->x() > 0);

    // (4) A click on the track beyond the thumb pages by one view.
    s.scrollToFrame(0);
    QTest::qWait(20);
    const QPointF beyond = bar->mapToScene(QPointF(bar->width() - 4, bar->height() / 2));
    QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, beyond.toPoint());
    QTest::qWait(20);
    CHECK(std::fabs(s.viewStartFrames() - s.viewSpanFrames()) < 1.0);
    // And back, with a click before the thumb.
    const QPointF before = bar->mapToScene(QPointF(2, bar->height() / 2));
    QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, before.toPoint());
    QTest::qWait(20);
    CHECK(s.viewStartFrames() < 1.0);

    // (5) Middle button, 20 small moves of 7.5 px over a clip-free lane:
    // the timeline pans with the hand, the lanes do not move, nor the headers.
    s.scrollToFrame(0);
    QTest::qWait(20);
    const double fpp = s.viewSpanFrames() / timeline->width();
    const double headerX = header->mapToScene(QPointF(0, 0)).x();
    const double scrollY = s.scrollY();
    const QPoint m0 = scene_centre(timeline).toPoint();
    std::vector<double> xs;
    QTest::mousePress(&view, Qt::MiddleButton, Qt::NoModifier, m0);
    for (int i = 1; i <= 20; ++i) {
        QTest::mouseMove(&view, m0 - QPoint(i * 8, i * 3));
        xs.push_back(s.viewStartFrames());
    }
    QTest::mouseRelease(&view, Qt::MiddleButton, Qt::NoModifier, m0 - QPoint(160, 60));
    QTest::qWait(20);
    std::fprintf(stderr, "edit pan viewStartFrames per step:");
    for (double v : xs) std::fprintf(stderr, " %.0f", v);
    std::fprintf(stderr, "\n");
    CHECK(std::fabs(s.viewStartFrames() - 160 * fpp) < 2 * fpp);
    for (std::size_t i = 1; i < xs.size(); ++i) CHECK(xs[i] >= xs[i - 1]);
    CHECK(s.scrollY() == scrollY);
    CHECK(header->mapToScene(QPointF(0, 0)).x() == headerX);
    // A pan the other way comes back with the hand.
    const QPoint m1 = scene_centre(timeline).toPoint();
    QTest::mousePress(&view, Qt::MiddleButton, Qt::NoModifier, m1);
    for (int i = 1; i <= 10; ++i) QTest::mouseMove(&view, m1 + QPoint(i * 8, 0));
    QTest::mouseRelease(&view, Qt::MiddleButton, Qt::NoModifier, m1 + QPoint(80, 0));
    QTest::qWait(20);
    CHECK(std::fabs(s.viewStartFrames() - 80 * fpp) < 2 * fpp);

    // The same pan at another zoom: zoomed out, 80 px are more frames.
    s.scrollToFrame(0);
    for (int i = 0; i < 4; ++i) wheel(view, scene_centre(timeline), QPoint(0, -120), Qt::ControlModifier);
    s.scrollToFrame(0);
    QTest::qWait(20);
    const double fppOut = s.viewSpanFrames() / timeline->width();
    CHECK(fppOut > fpp * 1.5);
    const QPoint z0 = scene_centre(timeline).toPoint();
    QTest::mousePress(&view, Qt::MiddleButton, Qt::NoModifier, z0);
    for (int i = 1; i <= 10; ++i) QTest::mouseMove(&view, z0 - QPoint(i * 8, 0));
    QTest::mouseRelease(&view, Qt::MiddleButton, Qt::NoModifier, z0 - QPoint(80, 0));
    QTest::qWait(20);
    CHECK(std::fabs(s.viewStartFrames() - 80 * fppOut) < 2 * fppOut);

    // (6) A left press on the timeline still reaches the session: it
    // selects the track under it.
    const int rowH = static_cast<int>(s.trackHeight());
    const QPointF onRow1 = timeline->mapToScene(QPointF(200, rowH + rowH / 2));
    QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, onRow1.toPoint());
    QTest::qWait(20);
    CHECK(s.selectedTrack() == 1);
    // Over a track header too the middle button pans, the header stays.
    s.scrollToFrame(0);
    QTest::qWait(20);
    const QPoint h0 = scene_centre(header).toPoint();
    QTest::mousePress(&view, Qt::MiddleButton, Qt::NoModifier, h0);
    for (int i = 1; i <= 10; ++i) QTest::mouseMove(&view, h0 - QPoint(i * 8, 0));
    QTest::mouseRelease(&view, Qt::MiddleButton, Qt::NoModifier, h0 - QPoint(80, 0));
    QTest::qWait(20);
    CHECK(s.viewStartFrames() > 0);
    CHECK(header->mapToScene(QPointF(0, 0)).x() == headerX);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (model_frames() != 0) return 1;
    if (bar_and_pan() != 0) return 1;
    std::printf("ui edit hscroll: all checks passed\n");
    return 0;
}
