// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the per-menu tests share: the real Main.qml on a fake engine at a
// given window size, a menu opened through its own show function (the
// toolbar button is not always on screen in a small window), and the checks
// every menu in the Edit menu's layout must pass: inside the window, no
// scrolling when it fits, every command row present, the item count.
#pragma once

#include <QGuiApplication>
#include <QKeyEvent>
#include <QMetaObject>
#include <QQuickItem>
#include <QQuickView>
#include <QStringList>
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

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace menu_test {

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::model;

inline QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems()) {
        if (QQuickItem* f = named(c, name)) return f;
    }
    return nullptr;
}

// How many entries of the panel's list are rows (not titles, not notes).
inline int row_count(QQuickItem* panel) {
    int rows = 0;
    for (const QVariant& v : panel->property("entries").toList()) {
        const QVariantMap e = v.toMap();
        if (e.contains(QStringLiteral("label")) && !e.contains(QStringLiteral("header")) &&
            e.value(QStringLiteral("note")).toBool() == false)
            ++rows;
    }
    return rows;
}

struct Window {
    KeyMap map;
    test::RecordingAdapter engine{2, api::testing::FakeEngine::engine_commands()};
    ModelDocument doc;
    SyntheticPeakSource peaks{48000, 120.0};
    SessionModel session{doc, peaks, true};
    KeyRouter router;
    ShellModel model;
    QQuickView view;

    static KeyMap load() {
        KeyMap m;
        std::string err;
        if (!KeyMap::load_file(std::string(SONORA_KEYMAP_DIR) + "/protools.json", m, err))
            std::fprintf(stderr, "keymap: %s\n", err.c_str());
        return m;
    }
    explicit Window(Snapshot initial = make_empty_session(2, 48000))
        : map(load()),
          doc(std::move(initial)),
          router(map, engine.info().implemented_commands,
                 [this](const std::string& c, const CommandContext& ctx) { return engine.send(c, ctx); }),
          model(engine, router) {
        session.installCommands(router.local());
        router.prepare(qt_device_chords(true));
    }
    bool open(int w, int h) {
        view.resize(w, h);
        view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&model)},
                                   {QStringLiteral("session"), QVariant::fromValue(&session)}});
        view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
        for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
        if (view.status() != QQuickView::Ready) return false;
        model.routeKeysFrom(&view);
        view.show();
        return QTest::qWaitForWindowExposed(&view);
    }
    QQuickItem* root() { return view.rootObject(); }
    void key(int k) {
        QKeyEvent press(QEvent::KeyPress, k, Qt::NoModifier, 0, 0, 0);
        QCoreApplication::sendEvent(&view, &press);
        QKeyEvent release(QEvent::KeyRelease, k, Qt::NoModifier, 0, 0, 0);
        QCoreApplication::sendEvent(&view, &release);
    }
};

// Opens `menu` at the toolbar's height, as its button would.
inline bool show_menu(QQuickItem* menu, const char* fn = "show", int track = -1) {
    bool ok = false;
    if (track < 0)
        ok = QMetaObject::invokeMethod(menu, fn, Q_ARG(QVariant, 20.0), Q_ARG(QVariant, 40.0));
    else
        ok = QMetaObject::invokeMethod(menu, fn, Q_ARG(QVariant, track), Q_ARG(QVariant, 20.0),
                                       Q_ARG(QVariant, 40.0));
    return ok && QTest::qWaitFor([&]() { return menu->isVisible(); });
}

// The checks for one open menu. `required` are the rows that are always
// offered; `optional` may be left out by the build; the row count must be
// the required rows plus the optional ones present.
inline int check_layout(Window& w, [[maybe_unused]] const QString& menu_name, const QString& panel_name,
                        const QStringList& required, const QStringList& optional,
                        int extra_rows = 0) {
    QQuickItem* panel = named(w.root(), panel_name);
    CHECK(panel != nullptr && panel->isVisible());
    // Inside the window, whatever its height.
    CHECK(panel->y() >= 0);
    CHECK(panel->y() + panel->height() <= w.view.height());
    CHECK(panel->x() >= 0 && panel->x() + panel->width() <= w.view.width());
    QQuickItem* flick = named(w.root(), panel_name + QStringLiteral("Flick"));
    CHECK(flick != nullptr);
    // Scrolls only when the content is taller than the window allows.
    if (flick->property("contentHeight").toReal() > flick->height()) {
        CHECK(panel->height() > w.view.height() - 200);
    }
    int expected = required.size() + extra_rows;
    for (const QString& n : required) CHECK(named(w.root(), n) != nullptr);
    for (const QString& n : optional)
        if (named(w.root(), n) != nullptr) ++expected;
    CHECK(row_count(panel) == expected);
    CHECK(w.model.textEntry());  // the open menu owns the keys
    return 0;
}

inline int close_with_escape(Window& w, const QString& menu_name) {
    QQuickItem* menu = named(w.root(), menu_name);
    CHECK(menu != nullptr);
    w.key(Qt::Key_Escape);
    CHECK(QTest::qWaitFor([&]() { return !menu->isVisible(); }));
    CHECK(!w.model.textEntry());
    return 0;
}

}  // namespace menu_test
