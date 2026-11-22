// SPDX-License-Identifier: GPL-3.0-or-later
//
// Setup > About Sonora is never hidden (owner request): without the host's
// model the item is still there and opens a bare window (the interface's
// version, the engine "unknown"); with it the same item opens the real one.
// The footer's "Sonora <version>" opens it too.
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QTest>
#include <cstdio>
#include <string>

#include "about_model.h"
#include "control_adapter.h"
#include "key_router.h"
#include "peak_source.h"
#include "qt_keys.h"
#include "register_types.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
#include "sonora/version.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::model;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems()) {
        if (QQuickItem* f = named(c, name)) return f;
    }
    return nullptr;
}

void click(QQuickView& view, QQuickItem* item) {
    QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier,
                      item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
}

int run(bool with_host) {
    api::testing::FakeEngine::Config cfg;
    cfg.tracks = 2;
    api::testing::FakeEngine fake(cfg);
    ControlAdapter engine(fake);
    std::string err;
    CHECK(engine.connect(err));
    KeyMap map;
    CHECK(KeyMap::load_file(std::string(SONORA_KEYMAP_DIR) + "/protools.json", map, err));
    ModelDocument doc(make_empty_session(2, 48000));
    SyntheticPeakSource peaks(48000, 120.0);
    SessionModel session(doc, peaks, true);
    KeyRouter router(map, engine.info().implemented_commands,
                     [&engine](const std::string& c, const CommandContext& ctx) {
                         return engine.send(c, ctx);
                     });
    session.installCommands(router.local());
    router.prepare(qt_device_chords(true));
    ShellModel model(engine, router);
    model.tick();

    QQuickView view;
    view.resize(1280, 720);
    view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&model)},
                               {QStringLiteral("session"), QVariant::fromValue(&session)}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
    CHECK(view.status() == QQuickView::Ready);
    QQuickItem* root = view.rootObject();
    std::unique_ptr<AboutHost> host;
    if (with_host) host = std::make_unique<AboutHost>(root, model);
    view.show();
    CHECK(QTest::qWaitForWindowExposed(&view));

    QQuickItem* win = named(root, QStringLiteral("aboutWindow"));
    CHECK(win != nullptr && !win->isVisible());
    click(view, named(root, QStringLiteral("setupMenuButton")));
    QQuickItem* item = named(root, QStringLiteral("setupAbout"));
    CHECK(item != nullptr);
    CHECK(QTest::qWaitFor([&]() { return item->isVisible(); }));
    click(view, item);
    CHECK(win->isVisible());
    CHECK(named(win, QStringLiteral("aboutUiVersion"))->property("value").toString() ==
          QString::fromLatin1(version::version()));
    if (!with_host) {
        CHECK(named(win, QStringLiteral("aboutEngineVersion"))->property("value").toString() ==
              QStringLiteral("unknown"));
    }
    click(view, named(win, QStringLiteral("aboutClose")));
    CHECK(!win->isVisible());

    // The footer names the version and opens the window.
    QQuickItem* footer = named(root, QStringLiteral("versionButton"));
    CHECK(footer != nullptr && footer->isVisible());
    CHECK(footer->property("text").toString() ==
          QStringLiteral("Sonora ") + QString::fromLatin1(version::version()));
    QQuickItem* keys = named(root, QStringLiteral("keysButton"));
    CHECK(keys != nullptr && keys->isVisible());
    const QRectF a(footer->mapToScene(QPointF(0, 0)), QSizeF(footer->width(), footer->height()));
    const QRectF b(keys->mapToScene(QPointF(0, 0)), QSizeF(keys->width(), keys->height()));
    CHECK(!a.intersects(b));
    click(view, footer);
    CHECK(win->isVisible());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (run(false) != 0) return 1;
    if (run(true) != 0) return 1;
    std::printf("ui_about_always_visible: all passed\n");
    return 0;
}
