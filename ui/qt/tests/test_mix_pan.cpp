// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window's middle-button pan (ADR-0300) the way a hand drags it: many
// small moves, not two jumps. The view must follow the pointer one for one
// (grab and drag), never overshoot and never jitter, with the pointer over a
// gap, a strip's free area or a fader.
#include <QGuiApplication>
#include <QPoint>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>
#include <QTest>
#include <cmath>
#include <cstdio>
#include <vector>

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

QPointF scene_centre(QQuickItem* item) {
    return item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
}


// Drags with the middle button in `steps` moves of `dx` px each; returns
// contentX after the press and after every move.
std::vector<double> drag(QQuickView& view, QQuickItem* flick, QPoint from, int steps, int dx) {
    std::vector<double> xs;
    const auto x = [&]() { return flick->property("contentX").toDouble(); };
    QTest::mousePress(&view, Qt::MiddleButton, Qt::NoModifier, from);
    xs.push_back(x());
    for (int i = 1; i <= steps; ++i) {
        QTest::mouseMove(&view, from + QPoint(i * dx, 0));
        xs.push_back(x());
    }
    QTest::mouseRelease(&view, Qt::MiddleButton, Qt::NoModifier, from + QPoint(steps * dx, 0));
    return xs;
}

void log(const char* what, const std::vector<double>& xs) {
    std::fprintf(stderr, "%s contentX per step:", what);
    for (double v : xs) std::fprintf(stderr, " %.1f", v);
    std::fprintf(stderr, "\n");
}

// `sign` = -1 drags left (the strips move left: contentX grows).
int check_drag(QQuickView& view, QQuickItem* flick, const char* what, QPoint at, double start) {
    const int steps = 20, dx = -5;
    flick->setProperty("contentX", start);
    QTest::qWait(20);
    const auto xs = drag(view, flick, at, steps, dx);
    log(what, xs);
    const double end = xs.back();
    CHECK(std::fabs(end - (start - steps * dx)) <= 1.0);
    // Never goes back and never past the pointer, at every step.
    for (std::size_t i = 1; i < xs.size(); ++i) {
        CHECK(xs[i] >= xs[i - 1] - 0.01);
        CHECK(xs[i] <= start - steps * dx + 1.0);
    }
    return 0;
}

int pan() {
    Rig r(35);
    CHECK(r.connect());
    QQuickView view;
    QQuickItem* root = show_mix(r, view, 1280, 720);
    CHECK(root != nullptr);
    QQuickItem* flick = named(root, QStringLiteral("mixStrips"));
    CHECK(flick != nullptr);
    QQuickItem* strip = named(root, QStringLiteral("faderZone5"))->parentItem();
    QQuickItem* fader = named(root, QStringLiteral("fader5"));
    CHECK(fader != nullptr);
    const QPoint gap = strip->mapToScene(QPointF(strip->width() + 1, 100)).toPoint();
    const QPoint top = strip->mapToScene(QPointF(strip->width() / 2, 4)).toPoint();
    const QPoint onFader = scene_centre(fader).toPoint();
    // From the start, and from the middle of the strips (content already moved).
    if (check_drag(view, flick, "gap", gap, 0) != 0) return 1;
    if (check_drag(view, flick, "strip top", top, 0) != 0) return 1;
    if (check_drag(view, flick, "fader", onFader, 0) != 0) return 1;
    if (check_drag(view, flick, "fader from 300", onFader, 300) != 0) return 1;
    // The fader did not move: a middle drag is the pan's, not the control's.
    // Dragged right, the strips come back with the hand.
    flick->setProperty("contentX", 400.0);
    QTest::qWait(20);
    const auto back = drag(view, flick, onFader, 20, 5);
    log("fader rightwards", back);
    CHECK(std::fabs(back.back() - 300.0) <= 1.0);
    for (std::size_t i = 1; i < back.size(); ++i) CHECK(back[i] <= back[i - 1] + 0.01);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (pan() != 0) return 1;
    std::printf("ui mix pan: all checks passed\n");
    return 0;
}
