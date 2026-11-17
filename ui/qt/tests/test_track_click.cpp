// SPDX-License-Identifier: GPL-3.0-or-later
//
// Selecting tracks with the real mouse in the real window, as Pro Tools:
// a click on a track name selects it, Shift-click extends a run, Ctrl-click
// toggles, in the Edit window (track header) and in the Mix window (strip
// name); the selected name is drawn highlighted; Ctrl+G opens the New Group
// dialog on the selection.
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
#include <QSignalSpy>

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



QPoint centre(QQuickItem* item) {
    return item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
}

void click(QQuickView& view, QQuickItem* item, Qt::KeyboardModifiers mods) {
    QTest::mouseClick(&view, Qt::LeftButton, mods, centre(item));
    QTest::qWait(20);
}

int select_in(const char* window, const char* prefix, const char* plate) {
    Rig r(6);
    CHECK(r.connect());
    QQuickView view;
    QQuickItem* root = show_mix(r, view, 1280, 720);
    CHECK(root != nullptr);
    r.session.setWindow(QString::fromLatin1(window));
    QTest::qWait(50);
    const auto name = [&](int i) {
        return named(root, QString::fromLatin1(prefix) + QString::number(i));
    };
    for (int i : {1, 3, 4}) CHECK(name(i) != nullptr && name(i)->isVisible());
    const auto picked = [&]() { return r.session.selectedTracks(); };

    click(view, name(1), Qt::NoModifier);
    CHECK(picked() == QList<int>({1}));
    click(view, name(3), Qt::ShiftModifier);
    CHECK(picked() == QList<int>({1, 2, 3}));
    click(view, name(4), Qt::ControlModifier);
    CHECK(picked() == QList<int>({1, 2, 3, 4}));
    click(view, name(2), Qt::ControlModifier);
    CHECK(picked() == QList<int>({1, 3, 4}));
    // The selected name is drawn highlighted, an unselected one is not.
    const QColor accent = QColor::fromRgba(theme::kAccent);
    QQuickItem* on = named(root, QString::fromLatin1(plate) + "3");
    CHECK(on != nullptr && on->isVisible());
    CHECK(on->property("color").value<QColor>() == accent);
    QQuickItem* off = named(root, QString::fromLatin1(plate) + "2");
    CHECK(off == nullptr || !off->isVisible() ||
          off->property("color").value<QColor>() != accent);

    QSignalSpy asked(&r.session, &SessionModel::groupDialogRequested);
    // The Pro Tools profile binds it (keymaps/protools.json); the default
    // map carries no group key.
    KeyMap pt;
    std::string err;
    CHECK(KeyMap::load_string(R"({"name":"t","bindings":{"ctrl+g":"group.new"}})", "t", pt, err));
    r.router.setMap(pt);
    KeyChord chord;
    chord.key = "g";
    chord.mods = kModCtrl;
    const RouteResult res = r.router.route(chord);
    CHECK(res.command == "group.new" && res.kind == RouteResult::Kind::Local);
    QTest::qWait(20);
    CHECK(asked.count() == 1);
    std::printf("  %s: ok\n", window);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (select_in("edit", "trackName", "trackNamePlate") != 0) return 1;
    if (select_in("mix", "stripName", "stripNamePlate") != 0) return 1;
    std::printf("ui track click: all checks passed\n");
    return 0;
}
