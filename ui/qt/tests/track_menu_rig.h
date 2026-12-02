// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Main window over a ModelDocument and a recording engine, for the Track
// menu tests: a few tracks, the Track Views model installed as in main.cpp,
// the bounce sources announced or not.
#pragma once

#include <QQuickItem>
#include <QQuickView>
#include <QTest>
#include <cstdio>
#include <string>
#include <vector>

#include "edit_controller.h"
#include "key_router.h"
#include "peak_source.h"
#include "qt_keys.h"
#include "recording_adapter.h"
#include "register_types.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/bounce_source.h"
#include "sonora/api/fake_engine.h"
#include "timeline_document.h"
#include "track_view_model.h"
#include "track_views.h"

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace sonora::ui::test {

inline QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems()) {
        if (QQuickItem* f = named(c, name)) return f;
    }
    return nullptr;
}

struct TrackMenuRig {
    KeyMap map = KeyMap::built_in_default();
    RecordingAdapter engine;
    ModelDocument doc;
    SyntheticPeakSource peaks{48000, 120.0};
    SessionModel session;
    KeyRouter router;
    ShellModel shell;
    TrackViews store{std::string()};
    TrackViewModel views;
    QQuickView view;

    static std::vector<bool>& no_arms() {
        static std::vector<bool> none;
        return none;
    }

    TrackMenuRig(int tracks, bool bounce_sources)
        : engine(static_cast<uint32_t>(tracks), api::testing::FakeEngine::engine_commands()),
          doc(make_empty_session(static_cast<uint32_t>(tracks), 48000)),
          session(doc, peaks, true),
          router(map, engine.info().implemented_commands,
                 [this](const std::string& c, const CommandContext& ctx) {
                     return engine.send(c, ctx);
                 }),
          shell(engine, router),
          views(store, source()) {
        engine.armed.assign(static_cast<std::size_t>(tracks), false);
        if (bounce_sources) {
            engine.set_capabilities({api::kCapabilityBounceSource});
        }
        session.installCommands(router.local());
        views.installCommands(router.local());
        session.controller().set_row_policy(&views);
        session.controller().set_viewport(1000, 900);
        router.setSelection([this]() { return session.selectedTrackForCommands(); });
        router.prepare(qt_device_chords(true));
    }

    TrackViewSource source() {
        return {[this] { return doc.snapshot().settings.session_id; },
                [this] { return static_cast<int>(doc.snapshot().edit->tracks.size()); },
                [this](int i) -> std::uint64_t { return track_id(i); },
                [this](int i) -> std::string {
                    return doc.snapshot().edit->tracks[static_cast<std::size_t>(i)]->name;
                },
                [this](int i) {
                    return i >= 0 && static_cast<std::size_t>(i) < engine.armed.size() &&
                           engine.armed[static_cast<std::size_t>(i)];
                },
                [this]() { return session.controller().selected_tracks(); }};
    }

    std::uint64_t track_id(int i) const {
        return doc.snapshot().edit->tracks[static_cast<std::size_t>(i)]->id;
    }
    const model::TrackMix& mix(int i) const {
        return *doc.snapshot().mix.find(track_id(i));
    }
    int track_count() const {
        return static_cast<int>(doc.snapshot().edit->tracks.size());
    }
    const model::TrackEdit& track(int i) const {
        return *doc.snapshot().edit->tracks[static_cast<std::size_t>(i)];
    }

    // Plain click on the first, Ctrl-click on the others: a selection that
    // need not be one run, as the operator makes it.
    void select(const std::vector<int>& rows) {
        bool first = true;
        for (const int r : rows) {
            session.clickTrack(r, first ? 0 : static_cast<int>(Qt::ControlModifier));
            first = false;
        }
    }

    bool show_window() {
        view.resize(1280, 720);
        view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&shell)},
                                   {QStringLiteral("session"), QVariant::fromValue(&session)}});
        view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
        for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
        if (view.status() != QQuickView::Ready) return false;
        shell.routeKeysFrom(&view);
        view.show();
        return QTest::qWaitForWindowExposed(&view);
    }
    QQuickItem* item(const char* name) {
        return named(view.rootObject(), QString::fromLatin1(name));
    }
    void click(QQuickItem* it, Qt::MouseButton button = Qt::LeftButton) {
        view.grabWindow();
        QTest::mouseClick(&view, button, Qt::NoModifier,
                          it->mapToScene(QPointF(it->width() / 2, it->height() / 2)).toPoint());
    }
    // A menu button's own click, as a test of the menu rather than of the pointer.
    void press(const char* name) {
        QQuickItem* it = item(name);
        // A menu row (MenuRow) has clicked(); other buttons carry a mouse argument.
        if (it != nullptr && !QMetaObject::invokeMethod(it, "clicked"))
            QMetaObject::invokeMethod(it, "clicked", Q_ARG(QVariant, QVariant()));
        QCoreApplication::processEvents();
    }
    bool available(const char* name) {
        QQuickItem* it = item(name);
        return it != nullptr && it->property("available").toBool();
    }
};

}  // namespace sonora::ui::test
