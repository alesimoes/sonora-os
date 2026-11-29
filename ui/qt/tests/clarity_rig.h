// SPDX-License-Identifier: GPL-3.0-or-later
//
// The shell over the fake engine with Main.qml loaded, for the tests of what
// the interface shows and takes on the Edit window, the Mix window and the
// insert panel: a session of a few tracks, the plug-ins a test asks for on
// the first track's slots, the track views wired as main.cpp wires them, and
// the helpers every such test needs (find an item by name, its rectangle in
// the window, its centre for a click).
#pragma once

#include <QCoreApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>
#include <QTest>
#include <cstdio>
#include <string>
#include <vector>

#include "control_adapter.h"
#include "insert_model.h"
#include "key_router.h"
#include "mix_model.h"
#include "panel_layout.h"
#include "peak_source.h"
#include "register_types.h"
#include "replica_document.h"
#include "send_model.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
#include "timeline_document.h"
#include "track_views_wiring.h"

namespace sonora::ui::test {

inline QString k(const char* s) { return QString::fromLatin1(s); }

inline QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems())
        if (QQuickItem* f = named(c, name)) return f;
    return nullptr;
}
inline QRectF rect_in(QQuickItem* root, QQuickItem* item) {
    return item->mapRectToItem(root, QRectF(0, 0, item->width(), item->height()));
}
inline QPoint centre(QQuickItem* i) { return i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint(); }

struct ClarityRig {
    static api::testing::FakeEngine::Config config(int tracks, std::vector<api::PluginInfo> plugins) {
        api::testing::FakeEngine::Config c;
        c.tracks = static_cast<uint32_t>(tracks);
        // Mono: the engine refuses a stereo plug-in on a mono track, and the rig's tracks are mono.
        for (api::PluginInfo& p : plugins) p.inputs = p.outputs = 1;
        if (!plugins.empty()) c.plugins = std::move(plugins);
        return c;
    }

    int plugin_count;
    api::testing::FakeEngine fake;
    ControlAdapter engine{fake};
    ReplicaDocument doc;
    SyntheticPeakSource peaks{48000, 120.0};
    SessionModel session{doc, peaks, true};
    KeyRouter router{KeyMap::built_in_default(), api::testing::FakeEngine::engine_commands(),
                     [this](const std::string& c, const CommandContext& ctx) { return engine.send(c, ctx); }};
    ShellModel shell{engine, router};
    InsertModel inserts{doc, session};
    SendModel sends{doc, session};
    MixModel mixer{session, MixModel::GainSender(), []() { return 0u; }, true};
    MemoryPanelSettings settings;
    TrackViewsWiring views{session, shell};
    QTemporaryDir dir;
    QQuickView view;
    QQuickItem* root = nullptr;

    explicit ClarityRig(int tracks = 3, std::vector<api::PluginInfo> plugins = {})
        : plugin_count(static_cast<int>(plugins.size())),
          fake(config(tracks, std::move(plugins))),
          doc([this](const api::ModelRequest& r) { return engine.submitModel(r); },
              make_empty_session(static_cast<uint32_t>(tracks), 48000)) {
        session.setSessionsDir(dir.path());
        inserts.setPanelSettings(&settings);
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u, const std::vector<api::CommandReply>& r) {
            if (doc.receive(u, r)) session.documentUpdated();
        });
        inserts.controller().set_param_sender([this](model::Id insert, const std::string& key, float value) {
            engine.send_plugin_parameter(insert, key, value);
        });
        ShellModel::PluginSinks sinks;
        sinks.catalog = [this](const api::PluginCatalog& c) { inserts.onCatalog(c); };
        sinks.frame = [this](const EngineFrame& f, bool alive) { inserts.onFrame(f, alive); };
        sinks.telemetry = [this](const api::PluginTelemetry& t) { inserts.onTelemetry(t); };
        shell.setPluginSinks(std::move(sinks));
        session.installCommands(router.local());
        views.model.installCommands(router.local());
        router.prepare({});
    }

    void settle() {
        for (int i = 0; i < 8; ++i) shell.tick();
        QCoreApplication::processEvents();
    }

    // Connects, puts plug-in i of the catalog on slot i of the first track,
    // and shows `window` ("edit" or "mix") at the given size.
    bool open(const char* window, int width = 1280, int height = 900) {
        std::string error, why;
        if (!engine.connect(error)) return false;
        settle();
        for (int i = 0; i < plugin_count; ++i)
            if (!inserts.controller().add(0, i, i, why)) {
                std::fprintf(stderr, "cannot add plug-in %d: %s\n", i, why.c_str());
                return false;
            }
        settle();
        if (!doc.synced()) return false;
        view.resize(width, height);
        views.expose(view);
        view.setInitialProperties({{k("shell"), QVariant::fromValue(&shell)},
                                   {k("session"), QVariant::fromValue(&session)},
                                   {k("inserts"), QVariant::fromValue(&inserts)},
                                   {k("mixer"), QVariant::fromValue(&mixer)},
                                   {k("sends"), QVariant::fromValue(&sends)}});
        view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
        for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
        if (view.status() != QQuickView::Ready) return false;
        session.setWindow(k(window));
        view.show();
        if (!QTest::qWaitForWindowExposed(&view)) return false;
        root = view.rootObject();
        polish();
        return true;
    }

    // Positioners take their places on the next frame: draw two.
    void polish() {
        QCoreApplication::processEvents();
        view.grabWindow();
        QCoreApplication::processEvents();
        view.grabWindow();
    }

    void show_panel(int slot, int width = kPanelDefaultWidth) {
        inserts.openPanel(0, slot);
        inserts.setPanelWidth(width);
        polish();
    }
};

}  // namespace sonora::ui::test
