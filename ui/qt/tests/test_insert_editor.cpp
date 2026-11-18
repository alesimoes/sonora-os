// SPDX-License-Identifier: GPL-3.0-or-later
//
// A plug-in's own editor from the insert panel (ADR-0088, amendment of
// 2026-11-15, item 5) on FakeEngine, through the real ControlAdapter and
// ShellModel tick:
//   open       the Editor button sends plugin.editor.open; Open comes back
//   raise      a second open is a raise: still Open, no second window
//   close      Closed, no banner
//   failed     the host's reason in a held banner, the generic controls
//              offered; dismissed, the banner goes and the offer stays
//   host gone  a host that stopped closes the editor with its reason, held
//   replay     a new connection replays the editor that stands
//   no editors an engine without plugin.editor offers no button
//   panel      the Editor button and the banner in the real QML
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>
#include <QTest>
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "control_adapter.h"
#include "insert_editor_controller.h"
#include "insert_model.h"
#include "key_router.h"
#include "mix_model.h"
#include "peak_source.h"
#include "register_types.h"
#include "replica_document.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

constexpr int kGain = 0;  // fake_catalog()

bool mentions(const std::string& text, const char* what) { return text.find(what) != std::string::npos; }

struct Rig {
    api::testing::FakeEngine fake;
    ControlAdapter engine{fake};
    ReplicaDocument doc{[this](const api::ModelRequest& r) { return engine.submitModel(r); },
                        make_empty_session(2, 48000)};
    SyntheticPeakSource peaks{48000, 120.0};
    SessionModel session{doc, peaks, true};
    KeyRouter router{KeyMap::built_in_default(), api::testing::FakeEngine::engine_commands(),
                     [this](const std::string& c, const CommandContext& ctx) { return engine.send(c, ctx); }};
    ShellModel shell{engine, router};
    InsertModel inserts{doc, session};
    MixModel mixer{session, MixModel::GainSender(), []() { return 0u; }, true};
    QTemporaryDir dir;
    model::Id gain = kNoId;

    static api::testing::FakeEngine::Config config(bool editors) {
        api::testing::FakeEngine::Config c;
        c.tracks = 2;
        if (!editors) c.capabilities = {api::kCapabilityPlayRange};
        return c;
    }

    explicit Rig(bool editors = true) : fake(config(editors)) {
        session.setSessionsDir(dir.path());
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u, const std::vector<api::CommandReply>& r) {
            if (doc.receive(u, r)) session.documentUpdated();
        });
        ShellModel::PluginSinks sinks;
        sinks.catalog = [this](const api::PluginCatalog& c) { inserts.onCatalog(c); };
        sinks.fault = [this](uint64_t insert, const std::string& text) { inserts.onFault(insert, text); };
        sinks.frame = [this](const EngineFrame& f, bool alive) { inserts.onFrame(f, alive); };
        sinks.editor = [this](const EngineEvent& e) { inserts.onEditorEvent(e); };
        shell.setPluginSinks(std::move(sinks));
        inserts.setEditorLink([this](const std::string& c, const CommandContext& ctx) { return engine.send(c, ctx); },
                              [this]() {
                                  const auto& caps = engine.info().capabilities;
                                  return std::find(caps.begin(), caps.end(), api::kCapabilityPluginEditor) !=
                                         caps.end();
                              });
        session.installCommands(router.local());
        router.prepare({});
    }

    bool connect_with_gain() {
        std::string error;
        if (!engine.connect(error)) {
            std::fprintf(stderr, "connect: %s\n", error.c_str());
            return false;
        }
        settle();
        std::string why;
        if (!inserts.controller().add(0, 0, kGain, why)) {
            std::fprintf(stderr, "add: %s\n", why.c_str());
            return false;
        }
        settle();
        gain = inserts.controller().slot(0, 0).insert;
        return doc.synced() && gain != kNoId;
    }
    void settle() {
        for (int i = 0; i < 8; ++i) shell.tick();
    }
    InsertEditorController& editors() { return inserts.editors(); }
    EditorView view() { return editors().view(0, 0); }
};

int open_raise_close() {
    Rig r;
    CHECK(r.connect_with_gain());
    CHECK(r.view().available && r.view().state == api::PluginEditorStatus::Closed);
    CHECK(r.view().banner == EditorBanner::None);
    std::string why;
    CHECK(!r.editors().open(0, 4, why) && mentions(why, "empty"));
    CHECK(r.editors().toggle(0, 0, why));
    r.settle();
    CHECK(r.view().state == api::PluginEditorStatus::Open && r.view().banner == EditorBanner::Open);
    CHECK(r.fake.editor_status(r.gain) == api::PluginEditorStatus::Open);
    CHECK(r.editors().open(0, 0, why));
    r.settle();
    CHECK(r.view().state == api::PluginEditorStatus::Open && r.fake.editor_raises() == 1);
    CHECK(r.editors().toggle(0, 0, why));
    r.settle();
    CHECK(r.view().state == api::PluginEditorStatus::Closed && r.view().banner == EditorBanner::None);
    return 0;
}

int failure_is_held_with_generic() {
    Rig r;
    CHECK(r.connect_with_gain());
    r.fake.script_editor_open_failure(r.gain, "no display to open a plugin editor on (DISPLAY is not set)");
    std::string why;
    CHECK(r.editors().open(0, 0, why));
    r.settle();
    EditorView v = r.view();
    CHECK(v.state == api::PluginEditorStatus::Failed && v.banner == EditorBanner::Unsupported);
    CHECK(v.offer_generic && mentions(v.text, "DISPLAY is not set") && mentions(v.text, "controls are below"));
    // Held: more ticks do not fade it.
    r.settle();
    CHECK(r.view().banner == EditorBanner::Unsupported);
    CHECK(r.editors().dismiss(0, 0));
    v = r.view();
    CHECK(v.banner == EditorBanner::None && v.offer_generic);
    // Not sticky: the next open tries again.
    CHECK(r.editors().toggle(0, 0, why));
    r.settle();
    CHECK(r.view().state == api::PluginEditorStatus::Open);
    return 0;
}

int host_gone_and_replay() {
    Rig r;
    CHECK(r.connect_with_gain());
    std::string why;
    CHECK(r.editors().open(0, 0, why));
    r.settle();
    r.fake.script_editor_host_stopped(0, "its plug-in host stopped and is restarting");
    r.settle();
    EditorView v = r.view();
    CHECK(v.state == api::PluginEditorStatus::Closed && v.banner == EditorBanner::Closed);
    CHECK(mentions(v.text, "host stopped"));
    // A new connection replays what stands, after the old states are dropped.
    CHECK(r.editors().open(0, 0, why));
    r.settle();
    r.inserts.onLinkReplaced();
    CHECK(r.view().state == api::PluginEditorStatus::Closed);
    std::string error;
    CHECK(r.engine.connect(error));
    r.settle();
    CHECK(r.view().state == api::PluginEditorStatus::Open);
    return 0;
}

int engine_without_editors() {
    Rig r(false);
    CHECK(r.connect_with_gain());
    CHECK(!r.view().available);
    std::string why;
    CHECK(!r.editors().open(0, 0, why) && mentions(why, "does not open plug-in editors"));
    return 0;
}

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems())
        if (QQuickItem* f = named(c, name)) return f;
    return nullptr;
}

int panel() {
    Rig r;
    CHECK(r.connect_with_gain());
    QQuickView view;
    view.resize(1280, 720);
    view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&r.shell)},
                               {QStringLiteral("session"), QVariant::fromValue(&r.session)},
                               {QStringLiteral("inserts"), QVariant::fromValue(&r.inserts)},
                               {QStringLiteral("mixer"), QVariant::fromValue(&r.mixer)}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
    for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
    CHECK(view.status() == QQuickView::Ready);
    r.session.setWindow(QStringLiteral("mix"));
    view.show();
    CHECK(QTest::qWaitForWindowExposed(&view));
    r.inserts.openPanel(0, 0);
    QCoreApplication::processEvents();
    QQuickItem* root = view.rootObject();
    QQuickItem* button = named(root, QStringLiteral("insertPanelEditor"));
    QQuickItem* banner = named(root, QStringLiteral("editorStatusBanner"));
    CHECK(button != nullptr && button->isVisible() && !button->property("active").toBool());
    CHECK(banner != nullptr && !banner->isVisible());
    r.inserts.toggleEditor();
    r.settle();
    QCoreApplication::processEvents();
    CHECK(button->property("active").toBool());
    CHECK(banner->isVisible() && banner->property("kind").toString() == QStringLiteral("open"));
    r.fake.script_editor_host_stopped(0, "its plug-in host stopped");
    r.settle();
    QCoreApplication::processEvents();
    CHECK(banner->property("kind").toString() == QStringLiteral("closed") && banner->property("held").toBool());
    QQuickItem* text = named(root, QStringLiteral("editorStatusText"));
    CHECK(text != nullptr && text->property("text").toString().contains(QStringLiteral("host stopped")));
    r.inserts.dismissEditorBanner();
    QCoreApplication::processEvents();
    CHECK(!banner->isVisible());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (open_raise_close() != 0) return 1;
    if (failure_is_held_with_generic() != 0) return 1;
    if (host_gone_and_replay() != 0) return 1;
    if (engine_without_editors() != 0) return 1;
    if (panel() != 0) return 1;
    std::printf("ui insert editor: all checks passed\n");
    return 0;
}
