// SPDX-License-Identifier: GPL-3.0-or-later
//
// The wheel and an open window. With any window, panel or menu open over the
// Edit or Mix window (the shell's floating windows, or the Mix window's own
// plug-in chooser), a wheel turn over a fader, a pan or the timeline changes
// nothing; with every window closed it changes them as before. The shield
// sits below the windows' own overlays, so what is open keeps the wheel.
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


double gain0(Rig& r) { return r.session.stripGain(0); }

int mix_wheel() {
    Rig r(4);
    CHECK(r.connect());
    QQuickView view;
    QQuickItem* root = show_mix(r, view, 1280, 720);
    CHECK(root != nullptr);
    QQuickItem* fader = named(root, QStringLiteral("fader0"));
    QQuickItem* shield = named(root, QStringLiteral("mixWheelShield"));
    CHECK(fader != nullptr && shield != nullptr);
    CHECK(!root->property("overlayOpen").toBool() && !shield->isVisible());

    // Nothing open: the wheel rides the fader.
    double g = gain0(r);
    wheel(view, scene_centre(fader), QPoint(0, 120), QPoint(), Qt::NoModifier);
    r.settle();
    CHECK(gain0(r) != g);

    // A window of the shell open (Window > Configuration): the same turn does nothing.
    r.session.setWindowConfigsOpen(true);
    QTest::qWait(20);
    CHECK(root->property("overlayOpen").toBool());
    g = gain0(r);
    wheel(view, scene_centre(fader), QPoint(0, 120), QPoint(), Qt::NoModifier);
    wheel(view, scene_centre(fader), QPoint(0, -120), QPoint(), Qt::ControlModifier);
    r.settle();
    CHECK(gain0(r) == g);
    r.session.setWindowConfigsOpen(false);
    QTest::qWait(20);
    CHECK(!root->property("overlayOpen").toBool());
    wheel(view, scene_centre(fader), QPoint(0, 120), QPoint(), Qt::NoModifier);
    r.settle();
    CHECK(gain0(r) != g);

    // The Mix window's own plug-in chooser open: the same, and the shield is
    // below it so its list keeps the wheel.
    r.inserts.openBrowser(0, 0);
    QTest::qWait(20);
    QQuickItem* browser = named(root, QStringLiteral("pluginBrowser"));
    CHECK(browser != nullptr && browser->isVisible());
    CHECK(shield->isVisible() && shield->z() < browser->z());
    g = gain0(r);
    wheel(view, scene_centre(fader), QPoint(0, 120), QPoint(), Qt::NoModifier);
    r.settle();
    CHECK(gain0(r) == g);
    return 0;
}

int edit_wheel() {
    Rig r(4);
    CHECK(r.connect());
    QQuickView view;
    QQuickItem* root = show_mix(r, view, 1280, 720);
    CHECK(root != nullptr);
    r.session.setWindow(QStringLiteral("edit"));
    QTest::qWait(50);
    QQuickItem* line = named(root, QStringLiteral("timeline"));
    QQuickItem* shield = named(root, QStringLiteral("editWheelShield"));
    CHECK(line != nullptr && shield != nullptr);
    CHECK(!shield->isVisible());
    const auto zoom = [&]() { return r.session.property("zoomText").toString(); };

    const QString z0 = zoom();
    wheel(view, scene_centre(line), QPoint(0, 120), QPoint(), Qt::ControlModifier);
    CHECK(zoom() != z0);

    r.session.setWindowConfigsOpen(true);
    QTest::qWait(20);
    CHECK(shield->isVisible());
    const QString z1 = zoom();
    wheel(view, scene_centre(line), QPoint(0, 120), QPoint(), Qt::ControlModifier);
    wheel(view, scene_centre(line), QPoint(0, -120), QPoint(), Qt::NoModifier);
    CHECK(zoom() == z1);
    r.session.setWindowConfigsOpen(false);
    QTest::qWait(20);
    wheel(view, scene_centre(line), QPoint(0, 120), QPoint(), Qt::ControlModifier);
    CHECK(zoom() != z1);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (mix_wheel() != 0) return 1;
    if (edit_wheel() != 0) return 1;
    std::printf("ui overlay wheel: all checks passed\n");
    return 0;
}
