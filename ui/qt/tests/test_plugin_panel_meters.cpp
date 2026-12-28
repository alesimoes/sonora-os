// SPDX-License-Identifier: GPL-3.0-or-later
//
// The insert panel's graphs and meters (ui.plugin_panel_meters):
//   empty     a graph with no data takes no height at all; one line says the
//             plug-in has published nothing
//   order     a plug-in that is not running leads with its reason and its
//             controls (disabled, visible), graphs below; a running one with
//             data keeps its graphs above
//   named     every graph has a title and names both axes with their units
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>
#include <QTest>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "control_adapter.h"
#include "insert_graphs.h"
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

constexpr int kComp = 2, kEq = 4;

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
    std::vector<std::pair<std::string, std::string>> sent;
    bool graphs_offered = true;
    uint64_t now = 5'000'000'000ull;
    model::Id eq = kNoId, comp = kNoId;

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
        inserts.controller().set_param_sender([this](model::Id insert, const std::string& key, float value) {
            engine.send_plugin_parameter(insert, key, value);
        });
        ShellModel::PluginSinks sinks;
        sinks.catalog = [this](const api::PluginCatalog& c) { inserts.onCatalog(c); };
        sinks.frame = [this](const EngineFrame& f, bool alive) { inserts.onFrame(f, alive); };
        sinks.telemetry = [this](const api::PluginTelemetry& t) { inserts.onTelemetry(t); };
        shell.setPluginSinks(std::move(sinks));
        inserts.setClock([this] { return now; });
        inserts.setGraphLink(
            [this](const std::string& c, const CommandContext& ctx) {
                sent.emplace_back(c, ctx.argument);
                return engine.send(c, ctx);
            },
            [this]() { return graphs_offered; });
        session.installCommands(router.local());
        router.prepare({});
    }

    bool connect_with_eq_and_comp() {
        std::string error, why;
        if (!engine.connect(error)) return false;
        settle();
        if (!inserts.controller().add(0, 0, kEq, why) || !inserts.controller().add(0, 1, kComp, why)) return false;
        settle();
        eq = inserts.controller().slot(0, 0).insert;
        comp = inserts.controller().slot(0, 1).insert;
        return doc.synced() && eq != kNoId && comp != kNoId;
    }
    void settle() {
        for (int i = 0; i < 8; ++i) shell.tick();
    }
    float value(const char* key) {
        settle();
        return fake.plugin_value(eq, key);
    }
    QVariantMap node(int number) { return inserts.panelNodes()[number - 1].toMap(); }
    std::string id(model::Id insert) { return std::to_string(insert); }
};

api::PluginTelemetry frame_for(model::Id insert, uint32_t sequence) {
    api::PluginTelemetry t;
    t.insert = insert;
    t.sequence = sequence;
    return t;
}

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems())
        if (QQuickItem* f = named(c, name)) return f;
    return nullptr;
}

QString text_of(QQuickItem* frame, const char* child) {
    QQuickItem* t = frame != nullptr ? named(frame, k(child)) : nullptr;
    return t != nullptr ? t->property("text").toString() : QString();
}

bool named_graph(QQuickItem* frame, const char* title, const char* x, const char* y) {
    return text_of(frame, "graphTitle").startsWith(k(title)) && text_of(frame, "graphAxes").contains(k(x))
           && text_of(frame, "graphAxes").contains(k(y)) && !text_of(frame, "graphTitle").isEmpty();
}

QQuickItem* first_prefixed(QQuickItem* item, const QString& prefix) {
    if (item->objectName().startsWith(prefix)) return item;
    for (QQuickItem* c : item->childItems())
        if (QQuickItem* f = first_prefixed(c, prefix)) return f;
    return nullptr;
}

double scene_y(QQuickItem* i) { return i->mapToScene(QPointF(0, 0)).y(); }

int panel() {
    Rig r;
    if (!r.connect_with_eq_and_comp()) return 1;
    QQuickView view;
    view.resize(1280, 900);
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
    QQuickItem* root = view.rootObject();

    // Empty: no frame yet. No graph has height, one line says why.
    r.inserts.openPanel(0, 1);
    QCoreApplication::processEvents();
    for (const char* n : {"transferFrame", "transferCurve", "grHistoryFrame", "frequencyFrame", "frequencyResponse"}) {
        QQuickItem* it = named(root, k(n));
        CHECK(it != nullptr && it->height() == 0 && !it->isVisible());
    }
    QQuickItem* line = named(root, k("insertPanelNoData"));
    CHECK(line != nullptr && line->isVisible());
    // While nothing is drawn the line has a box of its own.
    QQuickItem* box = named(root, k("insertPanelNoDataBox"));
    CHECK(box != nullptr && box->height() > 0);

    // Data: the graph appears, named, with its axes.
    api::PluginTelemetry t = frame_for(r.comp, 1);
    t.meter_mask = 0b111;
    t.meters = {7.5f, -12.0f, -19.5f};
    t.curves = {std::vector<float>(128, -30.0f)};
    t.gr_history.assign(api::kGrHistoryPoints, 6.0f);
    r.now = 5'000'000'000ull;
    r.inserts.onTelemetry(t);
    QCoreApplication::processEvents();
    QQuickItem* tf = named(root, k("transferFrame"));
    CHECK(tf != nullptr && tf->isVisible() && tf->height() > 100);
    CHECK(named_graph(tf, "TRANSFER CURVE", "input level (dB)", "output level (dB)"));
    CHECK(named_graph(named(root, k("grHistoryFrame")), "GAIN REDUCTION, LAST 4 S", "time", "gain reduction (dB"));
    CHECK(!named(root, k("insertPanelNoData"))->isVisible());
    // Running with data: the graphs lead.
    QQuickItem* tele = named(root, k("insertPanelTelemetry"));
    QQuickItem* param = first_prefixed(root, k("param_"));
    CHECK(tele != nullptr && param != nullptr);
    // With graphs drawn the box is gone: no blank band over the controls.
    view.grabWindow();
    CHECK(box->height() == 0);
    // The transfer curve takes the width the panel gives (within its design
    // size and its cap) and stays square in dB: the plot is as tall as wide.
    QQuickItem* tc = named(root, k("transferCurve"));
    QQuickItem* grm = named(root, k("grMeter"));
    CHECK(tc != nullptr && grm != nullptr);
    const auto expected = [&]() { return std::max(212.0, std::min(340.0, tele->width() - 8.0 - 44.0)); };
    CHECK(std::fabs(tc->width() - expected()) < 0.6 && std::fabs(tc->height() - (tc->width() - 12.0)) < 0.6);
    CHECK(std::fabs(tc->property("plotW").toDouble() - tc->property("plotH").toDouble()) < 0.6);
    CHECK(std::fabs(grm->height() - tc->height()) < 0.6);
    const double narrow = tc->width();
    r.inserts.setPanelWidth(720);
    QCoreApplication::processEvents();
    view.grabWindow();
    CHECK(tc->width() > narrow && std::fabs(tc->width() - expected()) < 0.6);
    // The history under it is as wide as the frame.
    QQuickItem* hist = named(root, k("grHistory"));
    CHECK(hist != nullptr && std::fabs(hist->width() - tele->width()) < 0.6);
    r.inserts.setPanelWidth(456);
    QCoreApplication::processEvents();
    view.grabWindow();
    CHECK(scene_y(tele) < scene_y(param));
    CHECK(param->isEnabled());

    // Not running: the reason, then the controls (disabled, visible), then the graphs.
    r.inserts.onFault(r.comp, "its probe exited with code 0 without an answer");
    QCoreApplication::processEvents();
    CHECK(named(root, k("insertPanelFault"))->isVisible());
    CHECK(param->isVisible() && !param->isEnabled());
    CHECK(scene_y(param) < scene_y(tele));
    CHECK(scene_y(named(root, k("insertPanelFault"))) < scene_y(param));

    // The EQ: its frequency response is named too, and empty it has no height.
    r.inserts.openPanel(0, 0);
    QCoreApplication::processEvents();
    QQuickItem* ff = named(root, k("frequencyFrame"));
    CHECK(ff != nullptr && ff->height() == 0);
    api::PluginTelemetry s = frame_for(r.eq, 1);
    s.meter_mask = 0b11;
    s.meters = {-14.0f, -13.0f};
    s.curves = {std::vector<float>(128, 0.0f)};
    r.inserts.onTelemetry(s);
    QCoreApplication::processEvents();
    CHECK(ff->height() >= 160 && named_graph(ff, "FREQUENCY RESPONSE", "frequency (Hz", "gain (dB)"));
    // Every point at the "no curve" level: no graph, and no "waiting" line.
    s.sequence = 2;
    s.meter_mask = 0;
    s.curves = {std::vector<float>(128, -200.0f)};
    r.inserts.onTelemetry(s);
    QCoreApplication::processEvents();
    CHECK(ff->height() == 0 && !ff->isVisible());
    CHECK(!named(root, k("insertPanelNoData"))->isVisible());
    std::printf("  panel: ok\n");
    return 0;
}

// The slice D graphs (harmonics, LFO, echoes) have no plug-in on FakeEngine, so
// the component is loaded on its own with the data a plug-in would publish.
int shape_graphs() {
    QVariantList none, v128, v7;
    for (int i = 0; i < 128; ++i) v128 << -20.0;
    for (int i = 0; i < 7; ++i) v7 << -30.0;
    struct Case { const char* kind; const char* frame; const char* title; const char* x; const char* y; };
    const Case cases[] = {{"shape", "shapeFrame", "LFO SHAPE", "time (one cycle)", "modulation"},
                          {"decay", "decayFrame", "ECHOES", "time (s", "level (dB)"},
                          {"transfer", "harmonicsFrame", "ADDED HARMONICS", "harmonic number", "(dB)"}};
    for (const Case& c : cases) {
        for (bool data : {false, true}) {
            QQuickView view;
            const bool harm = std::string(c.kind) == "transfer";
            view.setInitialProperties({{k("kind"), k(c.kind)},
                                       {k("curve"), data && !harm ? v128 : none},
                                       {k("auxId"), harm ? k("harmonics") : k("")},
                                       {k("auxCurve"), data && harm ? v7 : none}});
            view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/InsertShapeGraphs.qml")));
            for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
            CHECK(view.status() == QQuickView::Ready);
            view.resize(300, 300);
            view.show();
            CHECK(QTest::qWaitForWindowExposed(&view));
            QQuickItem* f = named(view.rootObject(), k(c.frame));
            CHECK(f != nullptr);
            if (!data) {
                CHECK(f->height() == 0 && view.rootObject()->height() == 0);
            } else {
                CHECK(f->height() > 100);
                CHECK(named_graph(f, c.title, c.x, c.y));
            }
        }
    }
    std::printf("  shape graphs: ok\n");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (panel() != 0) return 1;
    if (shape_graphs() != 0) return 1;
    std::printf("ui plugin panel meters: all checks passed\n");
    return 0;
}
