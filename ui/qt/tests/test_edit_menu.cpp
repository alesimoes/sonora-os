// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Edit menu (EditMenu.qml on MenuList.qml/MenuRow.qml) in the real
// Main.qml: its top level fits a 1080 px screen without scrolling, each row
// shows the active profile's key, a row with nothing to act on is dimmed
// and still there, the long groups open as submenus, and the keyboard
// drives it (Up/Down/Return/Right/Left/Esc) while the profile's keys wait.

#include <QGuiApplication>
#include <QKeyEvent>
#include <QQuickItem>
#include <QQuickView>
#include <QTest>
#include <cstdio>
#include <string>

#include "key_router.h"
#include "peak_source.h"
#include "qt_keys.h"
#include "recording_adapter.h"
#include "register_types.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
#include "sonora/keymap.h"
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

constexpr uint32_t kRate = 48000;

void key(QQuickView& view, int k) {
    QKeyEvent press(QEvent::KeyPress, k, Qt::NoModifier, 0, 0, 0);
    QCoreApplication::sendEvent(&view, &press);
    QKeyEvent release(QEvent::KeyRelease, k, Qt::NoModifier, 0, 0, 0);
    QCoreApplication::sendEvent(&view, &release);
}

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems()) {
        if (QQuickItem* f = named(c, name)) return f;
    }
    return nullptr;
}

QQuickItem* shown(QQuickItem* root, const QString& name) {
    QQuickItem* item = nullptr;
    (void)QTest::qWaitFor([&]() {
        item = named(root, name);
        return item != nullptr && item->isVisible();
    });
    return item;
}

void click(QQuickView& view, QQuickItem* item) {
    const QPointF p = item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
    QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, p.toPoint());
}

int test_menu() {
    KeyMap map;
    std::string err;
    CHECK(KeyMap::load_file(std::string(SONORA_KEYMAP_DIR) + "/protools.json", map, err));
    test::RecordingAdapter engine(2, api::testing::FakeEngine::engine_commands());
    ModelDocument doc(make_empty_session(2, kRate));
    SyntheticPeakSource peaks(kRate, 120.0);
    SessionModel session(doc, peaks, true);
    KeyRouter router(map, engine.info().implemented_commands,
                     [&engine](const std::string& c, const CommandContext& ctx) {
                         return engine.send(c, ctx);
                     });
    session.installCommands(router.local());
    router.prepare(qt_device_chords(true));
    ShellModel model(engine, router);

    QQuickView view;
    view.resize(1920, 1080);
    view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&model)},
                               {QStringLiteral("session"), QVariant::fromValue(&session)}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
    for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
    CHECK(view.status() == QQuickView::Ready);
    model.routeKeysFrom(&view);
    view.show();
    CHECK(QTest::qWaitForWindowExposed(&view));
    QQuickItem* root = view.rootObject();

    QQuickItem* menu = named(root, QStringLiteral("editMenu"));
    CHECK(menu != nullptr && !menu->isVisible());
    click(view, named(root, QStringLiteral("editMenuButton")));
    CHECK(menu->isVisible());
    CHECK(model.textEntry());   // the menu owns the keys while open

    // The top level fits a 1080 px screen: nothing to scroll.
    QQuickItem* flick = named(root, QStringLiteral("editMenuPanelFlick"));
    CHECK(flick != nullptr);
    CHECK(flick->property("contentHeight").toReal() <= flick->height());

    // The profile's key, as a label, on the row.
    QQuickItem* undo = shown(root, QStringLiteral("editUndo"));
    CHECK(undo != nullptr);
    const QString shortcut = undo->property("shortcut").toString();
    CHECK(!shortcut.isEmpty());
    CHECK(shortcut.compare(model.keyFor(QStringLiteral("edit.undo")), Qt::CaseInsensitive) == 0);

    // Nothing to redo: the row is dimmed, not hidden.
    QQuickItem* redo = shown(root, QStringLiteral("editRedo"));
    CHECK(redo != nullptr && redo->isVisible() && !redo->property("available").toBool());

    // Submenus: their rows exist only while open.
    CHECK(named(root, QStringLiteral("editLoops")) == nullptr);
    click(view, shown(root, QStringLiteral("editWindowsMenu")));
    QQuickItem* loops = shown(root, QStringLiteral("editLoops"));
    CHECK(loops != nullptr);
    QQuickItem* sub = named(root, QStringLiteral("editSubmenu"));
    CHECK(sub != nullptr && sub->isVisible());

    // The vocal pitch editor is found under Clip.
    click(view, shown(root, QStringLiteral("editClipMenu")));
    CHECK(shown(root, QStringLiteral("editVocalPitch")) != nullptr);

    // Esc closes it all and gives the profile its keys back.
    key(view, Qt::Key_Escape);
    CHECK(QTest::qWaitFor([&]() { return !menu->isVisible(); }));
    CHECK(!model.textEntry());

    // Keyboard: Down skips the section titles; three steps reach Undo History.
    click(view, named(root, QStringLiteral("editMenuButton")));
    CHECK(menu->isVisible());
    QQuickItem* panel = named(root, QStringLiteral("editMenuPanel"));
    CHECK(panel != nullptr);
    CHECK(QTest::qWaitFor([&]() { return panel->hasActiveFocus(); }));
    key(view, Qt::Key_Down);
    CHECK(panel->property("currentIndex").toInt() == 1);
    key(view, Qt::Key_Down);
    key(view, Qt::Key_Down);
    key(view, Qt::Key_Return);
    CHECK(!menu->isVisible());
    CHECK(session.undoHistoryOpen());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (test_menu()) return 1;
    std::printf("ui edit menu: ok\n");
    return 0;
}
