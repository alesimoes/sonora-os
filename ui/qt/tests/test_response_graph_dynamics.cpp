// SPDX-License-Identifier: GPL-3.0-or-later
//
// How far a dynamic EQ band has moved (ADR-0396), on FakeEngine's EQ with a
// range and a "_dyn" meter given to Bell 1: the graph draws from the node to
// where the gain stands, the band's section says the same number, and neither
// does for a range of 0 or a frame that went stale. The band's level is drawn
// against its threshold on the section, with a range of 0 too.
#include <QGuiApplication>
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

constexpr int kEq = 4;

QString k(const char* s) { return QString::fromLatin1(s); }

struct Rig {
    api::testing::FakeEngine fake{config()};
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
    uint64_t now = 5'000'000'000ull;
    model::Id eq = kNoId;
    uint32_t dyn_slot = 0;
    uint32_t sequence = 0;

    static api::testing::FakeEngine::Config config() {
        api::testing::FakeEngine::Config c;
        c.tracks = 2;
        return c;
    }

    Rig() {
        session.setSessionsDir(dir.path());
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u, const std::vector<api::CommandReply>& r) {
            if (doc.receive(u, r)) session.documentUpdated();
        });
        ShellModel::PluginSinks sinks;
        sinks.catalog = [this](const api::PluginCatalog& c) { inserts.onCatalog(c); };
        shell.setPluginSinks(std::move(sinks));
        inserts.setClock([this] { return now; });
        session.installCommands(router.local());
        router.prepare({});
    }

    void settle() {
        for (int i = 0; i < 8; ++i) shell.tick();
    }

    bool connect_with_eq() {
        std::string error, why;
        if (!engine.connect(error)) return false;
        settle();
        if (!inserts.controller().add(0, 0, kEq, why)) return false;
        settle();
        eq = inserts.controller().slot(0, 0).insert;
        return doc.synced() && eq != kNoId;
    }

    // The catalog again, Bell 1 with a dynamic range of `range` dB.
    void give_bell1_dynamics(float range) {
        api::PluginCatalog c;
        c.plugins = inserts.controller().plugins();
        api::PluginInfo& p = c.plugins[kEq];
        if (!p.params.empty() && p.params.back().key == "b1_range") {
            p.params.back().default_value = range;
        } else {
            api::PluginParam thr;
            thr.index = static_cast<uint32_t>(p.params.size());
            thr.key = "b1_threshold";
            thr.name = "Bell 1 threshold";
            thr.min = -80.0f;
            thr.max = 0.0f;
            thr.default_value = -30.0f;
            thr.unit = "dB";
            p.params.push_back(thr);
            api::PluginParam r;
            r.index = static_cast<uint32_t>(p.params.size());
            r.key = "b1_range";
            r.name = "Bell 1 dynamic range";
            r.min = -24.0f;
            r.max = 24.0f;
            r.default_value = range;
            r.unit = "dB";
            p.params.push_back(r);
            api::PluginMeterInfo l;
            l.slot = static_cast<uint32_t>(p.meters.size());
            l.id = "b1_level";
            l.name = "Bell 1 level";
            l.unit = "dB";
            l.kind = static_cast<uint32_t>(api::PluginMeterKind::Other);
            l.min = -80.0f;
            l.max = 0.0f;
            p.meters.push_back(l);
            api::PluginMeterInfo m;
            m.slot = static_cast<uint32_t>(p.meters.size());
            m.id = "b1_dyn";
            m.name = "Bell 1 dynamic";
            m.unit = "dB";
            m.kind = static_cast<uint32_t>(api::PluginMeterKind::Other);
            m.min = -24.0f;
            m.max = 24.0f;
            p.meters.push_back(m);
        }
        dyn_slot = static_cast<uint32_t>(p.meters.size() - 1);
        inserts.onCatalog(c);
    }

    void publish(float moved, float level) {
        api::PluginTelemetry t;
        t.insert = eq;
        t.sequence = ++sequence;
        t.meter_mask = 3u << (dyn_slot - 1);
        t.meters.assign(dyn_slot + 1, 0.0f);
        t.meters[dyn_slot] = moved;
        t.meters[dyn_slot - 1] = level;
        t.curves = {std::vector<float>(128, 0.0f)};
        inserts.onTelemetry(t);
        QCoreApplication::processEvents();
    }

    QVariantMap node(int number) { return inserts.panelNodes()[number - 1].toMap(); }
};

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item == nullptr) return nullptr;
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems())
        if (QQuickItem* f = named(c, name)) return f;
    return nullptr;
}

int only_dynamic_bands_name_a_meter() {
    Rig r;
    CHECK(r.connect_with_eq());
    r.inserts.openPanel(0, 0);
    CHECK(r.node(2)[k("dynMeter")].toString().isEmpty());
    r.give_bell1_dynamics(-6.0f);
    CHECK(r.node(2)[k("dynMeter")].toString() == k("b1_dyn"));
    CHECK(r.node(1)[k("dynMeter")].toString().isEmpty());
    r.give_bell1_dynamics(0.0f);
    CHECK(r.node(2)[k("dynMeter")].toString().isEmpty());
    std::printf("  dynamic bands: ok\n");
    return 0;
}

int graph_and_section_show_the_movement() {
    Rig r;
    CHECK(r.connect_with_eq());
    QQuickView view;
    view.resize(1280, 800);
    view.setInitialProperties({{k("shell"), QVariant::fromValue(&r.shell)},
                               {k("session"), QVariant::fromValue(&r.session)},
                               {k("inserts"), QVariant::fromValue(&r.inserts)},
                               {k("mixer"), QVariant::fromValue(&r.mixer)}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
    for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
    CHECK(view.status() == QQuickView::Ready);
    r.session.setWindow(k("mix"));
    view.show();
    CHECK(QTest::qWaitForWindowExposed(&view));
    r.inserts.openPanel(0, 0);
    r.give_bell1_dynamics(-6.0f);
    r.publish(-3.2f, -24.0f);

    QQuickItem* root = view.rootObject();
    QQuickItem* moved = named(root, k("graphDyn_2"));
    CHECK(moved != nullptr && moved->isVisible());
    // A cut stands below the node: further down the plot.
    CHECK(moved->property("nowY").toReal() > moved->property("setY").toReal());
    CHECK(named(moved, k("graphDynStem"))->height() > 0);
    CHECK(named(moved, k("graphDynText"))->property("text").toString() == k("-3.2 dB"));
    CHECK(!named(root, k("graphDyn_1"))->isVisible());
    QQuickItem* heading = named(root, k("sectionDynamic_Bell 1"));
    CHECK(heading != nullptr && heading->isVisible());
    CHECK(heading->property("text").toString() == k("NOW -3.2 dB"));
    CHECK(!named(root, k("sectionDynamic_Low shelf"))->isVisible());
    // The graph says it, so no bar repeats it.
    CHECK(!named(root, k("meter_b1_dyn"))->isVisible());
    CHECK(!named(root, k("meter_b1_level"))->isVisible());
    CHECK(moved->property("over").toBool());
    // The level against the threshold, with what passes it.
    QQuickItem* level = named(root, k("sectionLevel_Bell 1"));
    CHECK(level != nullptr && level->isVisible() && !named(root, k("sectionLevel_Low shelf"))->isVisible());
    CHECK(named(level, k("bandLevelText"))->property("text").toString() == k("-24.0 dB  +6.0 over"));
    CHECK(named(level, k("bandLevelOver"))->width() > 0);
    CHECK(named(level, k("bandMovedText"))->property("text").toString() == k("-3.2 of -6.0 dB"));
    r.publish(0.0f, -50.0f);
    CHECK(named(level, k("bandLevelOver"))->width() == 0);
    CHECK(!named(root, k("graphDyn_2"))->property("over").toBool());
    // No range: the level stays and the band says it does nothing.
    r.give_bell1_dynamics(0.0f);
    r.publish(0.0f, -24.0f);
    level = named(root, k("sectionLevel_Bell 1"));
    CHECK(level != nullptr && level->isVisible());
    CHECK(named(level, k("bandMovedText"))->property("text").toString() == k("Range 0: does nothing"));
    r.give_bell1_dynamics(-6.0f);
    r.publish(-3.2f, -24.0f);

    // The frames stop: nothing is drawn from the last one.
    r.now += 2'000'000'000ull;
    r.inserts.onFrame(EngineFrame{}, true);
    QCoreApplication::processEvents();
    moved = named(root, k("graphDyn_2"));
    CHECK(moved != nullptr && !moved->isVisible());
    CHECK(!named(root, k("sectionDynamic_Bell 1"))->isVisible());
    std::printf("  graph and section: ok\n");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (only_dynamic_bands_name_a_meter() != 0) return 1;
    if (graph_and_section_show_the_movement() != 0) return 1;
    std::printf("ui response graph dynamics: all checks passed\n");
    return 0;
}
