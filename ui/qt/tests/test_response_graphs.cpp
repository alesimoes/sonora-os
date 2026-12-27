// SPDX-License-Identifier: GPL-3.0-or-later
//
// The response graphs of the insert panel (ADR-0272, docs/design/
// response-graphs.md) on FakeEngine:
//   bands      an EQ's parameters become numbered nodes, a filter has no gain
//   drag       a node drag sets its band's parameters, clamped, and is
//              recorded once at its end; wheel is Q, double-click bypass, Alt-click reset
//   threshold  the dynamics graph's only handle snaps to 0.5 dB, 0.1 fine
//   watch      the spectrum is watched while an EQ's editor is visible, and
//              again after a new connection; never for a dynamics plugin
//   data       the history is the engine's 120 points; a frame that went
//              stale draws no data
//   wire       the plugin's own nodes (PluginTelemetry::nodes) replace the
//              key-suffix guess, which stays the fallback; a ceiling is a handle
//   qml        the views load, draw an empty and a stale panel, and a mouse
//              drag of a node in the real panel moves the parameter
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>
#include <QTest>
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
    std::vector<std::pair<std::string, std::string>> sent;   // plugin.graph.* commands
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

bool near(double a, double b, double eps = 1e-3) { return std::fabs(a - b) < eps; }

api::PluginTelemetry frame_for(model::Id insert, uint32_t sequence) {
    api::PluginTelemetry t;
    t.insert = insert;
    t.sequence = sequence;
    return t;
}

int bands_and_nodes() {
    Rig r;
    CHECK(r.connect_with_eq_and_comp());
    r.inserts.openPanel(0, 0);
    CHECK(r.inserts.panelGraphKind() == k("frequency") && r.inserts.panelGraphCurve() == k("response"));
    const QVariantList nodes = r.inserts.panelNodes();
    CHECK(nodes.size() == 4);
    CHECK(r.node(1)[k("name")].toString() == k("Low shelf") && !r.node(1)[k("hasQ")].toBool() &&
          r.node(1)[k("hasGain")].toBool());
    CHECK(r.node(2)[k("name")].toString() == k("Bell 1") && r.node(2)[k("hasQ")].toBool());
    CHECK(near(r.node(2)[k("freq")].toReal(), 400) && near(r.node(2)[k("gain")].toReal(), -4) &&
          near(r.node(2)[k("q")].toReal(), 1.2));
    CHECK(!r.node(2)[k("bypassed")].toBool() && r.node(2)[k("hasOn")].toBool());
    // A node is lettered with its band's own tag, not a running number.
    CHECK(r.node(1)[k("label")].toString() == k("LS") && r.node(2)[k("label")].toString() == k("B1"));
    CHECK(band_tag("High-pass", 1) == "HP" && band_tag("Low-pass", 2) == "LP" && band_tag("High shelf", 4) == "HS");
    CHECK(band_tag("Bell 4", 8) == "B4" && band_tag("Low-mid frequency band", 3) == "LMF");
    CHECK(band_tag("", 7) == "7" && band_tag("--", 3) == "3");
    // The compressor is a transfer graph with no bands.
    r.inserts.openPanel(0, 1);
    CHECK(r.inserts.panelGraphKind() == k("transfer") && r.inserts.panelNodes().isEmpty());
    r.inserts.closePanel();
    CHECK(r.inserts.panelGraphKind() == k("none") && r.inserts.panelNodes().isEmpty());
    std::printf("  bands and nodes: ok\n");
    return 0;
}

int drag_wheel_toggle_reset() {
    Rig r;
    CHECK(r.connect_with_eq_and_comp());
    r.inserts.openPanel(0, 0);
    // A drag: the node is at the pointer at once, the engine hears each move.
    r.inserts.graphNodeMove(2, 1000.0, 6.0);
    CHECK(near(r.node(2)[k("freq")].toReal(), 1000) && near(r.node(2)[k("gain")].toReal(), 6));
    CHECK(near(r.value("b1_freq"), 1000) && near(r.value("b1_gain"), 6));
    r.inserts.graphNodeMove(2, 1.0e6, 100.0);   // clamps to the parameter's range
    CHECK(near(r.value("b1_freq"), 20000) && near(r.value("b1_gain"), 24));
    r.inserts.graphNodeMove(2, 1000.0, 6.0);
    r.inserts.graphNodeEnd();
    r.settle();
    // The gesture is recorded once, at its end, in the session's mix state
    // (parameter values are never undo steps, like a knob's).
    const model::InsertMix* mix = r.doc.snapshot().mix.find_insert(r.eq);
    CHECK(mix != nullptr);
    int recorded = 0;
    for (const auto& p : mix->params) {
        if (p.key == "b1_freq") recorded += near(p.value, 1000);
        if (p.key == "b1_gain") recorded += near(p.value, 6);
    }
    CHECK(recorded == 2);
    CHECK(near(r.node(2)[k("freq")].toReal(), 1000) && near(r.node(2)[k("gain")].toReal(), 6));

    // A filter-like band without gain moves in frequency only: the low shelf
    // has gain here, so check the pinned case on the helper.
    GraphKind kind = GraphKind::None;
    const api::PluginInfo& eq = r.inserts.controller().plugins()[kEq];
    const api::PluginCurveInfo* c = graph_curve(eq, kind);
    CHECK(c != nullptr && kind == GraphKind::Frequency);
    api::PluginInfo filter = eq;
    filter.params.erase(filter.params.begin() + 2);   // low_gain: nothing to drag vertically
    const std::vector<GraphBand> bands = graph_bands(filter, c->id);
    CHECK(bands.size() == 4 && bands[0].gain == nullptr && bands[1].gain != nullptr);

    // Wheel: Q a sixth of an octave a step. Double-click: bypass, and back.
    r.inserts.graphNodeWheel(2, 6);
    CHECK(near(r.value("b1_q"), 2.4, 0.01));
    r.inserts.graphNodeToggle(2);
    CHECK(r.value("b1_on") == 0.0f && r.node(2)[k("bypassed")].toBool());
    r.inserts.graphNodeToggle(2);
    CHECK(r.value("b1_on") == 1.0f && !r.node(2)[k("bypassed")].toBool());
    // Alt-click: the band's defaults.
    r.inserts.graphNodeMove(2, 900.0, 3.0);
    r.inserts.graphNodeReset(2);
    CHECK(near(r.value("b1_freq"), 400) && near(r.value("b1_gain"), -4) && near(r.value("b1_q"), 1.2));
    // A band that is not there changes nothing.
    r.inserts.graphNodeMove(9, 500.0, 1.0);
    CHECK(near(r.value("b1_freq"), 400));
    std::printf("  drag, wheel, toggle, reset: ok\n");
    return 0;
}

int threshold_handle() {
    Rig r;
    CHECK(r.connect_with_eq_and_comp());
    // The fake compressor's threshold is a 0..1 knob; the real one is in dB.
    api::PluginCatalog cat;
    cat.plugins = r.inserts.controller().plugins();
    api::PluginParam& t = cat.plugins[kComp].params[0];
    t.min = -60.0f;
    t.max = 0.0f;
    t.default_value = -24.0f;
    r.inserts.onCatalog(cat);
    r.inserts.openPanel(0, 1);
    CHECK(r.inserts.panelThreshold()[k("available")].toBool() && near(r.inserts.panelThreshold()[k("value")].toReal(), -24));
    // The fake engine clamps to its own 0..1 range, so read what the panel
    // holds: the gesture's value, as the handle shows it.
    const auto held = [&] { return r.inserts.panelThreshold()[k("value")].toReal(); };
    r.inserts.graphThresholdMove(-23.74, false);
    CHECK(near(held(), -23.5));
    r.inserts.graphThresholdMove(-23.74, true);
    CHECK(near(held(), -23.7));
    r.inserts.graphThresholdMove(-100.0, false);
    CHECK(near(held(), -60.0));
    r.inserts.graphNodeEnd();
    std::printf("  threshold: ok\n");
    return 0;
}

int watch_lifecycle() {
    Rig r;
    CHECK(r.connect_with_eq_and_comp());
    using Sent = std::vector<std::pair<std::string, std::string>>;
    const auto watch = [&](model::Id i) { return std::make_pair(std::string("plugin.graph.watch"), r.id(i)); };
    const auto unwatch = [&](model::Id i) { return std::make_pair(std::string("plugin.graph.unwatch"), r.id(i)); };

    // Not visible, not watched.
    r.inserts.openPanel(0, 0);
    CHECK(r.sent.empty());
    r.inserts.setGraphsVisible(true);
    CHECK(r.sent == Sent{watch(r.eq)});
    // Hidden or minimised: stopped; back: watched.
    r.inserts.setGraphsVisible(false);
    CHECK(r.sent == (Sent{watch(r.eq), unwatch(r.eq)}));
    r.inserts.setGraphsVisible(true);
    r.sent.clear();
    // Closing the panel stops it.
    r.inserts.closePanel();
    CHECK(r.sent == Sent{unwatch(r.eq)});
    r.inserts.openPanel(0, 0);
    r.sent.clear();
    // A new connection forgot every watch.
    r.inserts.onLinkReplaced();
    CHECK(r.sent == Sent{watch(r.eq)});
    // A dynamics panel has no spectrum: the EQ is let go and nothing watched.
    r.sent.clear();
    r.inserts.openPanel(0, 1);
    CHECK(r.sent == Sent{unwatch(r.eq)});
    // The insert gone: no watch survives it.
    r.inserts.openPanel(0, 0);
    r.sent.clear();
    r.inserts.remove(0, 0);
    r.settle();
    CHECK(r.sent == Sent{unwatch(r.eq)});

    // An engine that does not announce plugin.graphs is sent nothing.
    Rig plain;
    plain.graphs_offered = false;
    CHECK(plain.connect_with_eq_and_comp());
    plain.inserts.setGraphsVisible(true);
    plain.inserts.openPanel(0, 0);
    CHECK(plain.sent.empty());
    std::printf("  watch lifecycle: ok\n");
    return 0;
}

int graph_data() {
    Rig r;
    CHECK(r.connect_with_eq_and_comp());
    r.inserts.openPanel(0, 1);
    CHECK(!r.inserts.panelGraphData()[k("live")].toBool());
    api::PluginTelemetry t = frame_for(r.comp, 1);
    t.meter_mask = 0b111;
    t.meters = {7.5f, -12.0f, -19.5f};   // gr, in, out
    t.curves = {std::vector<float>(128, -3.0f)};
    for (uint32_t i = 0; i < api::kGrHistoryPoints; ++i) t.gr_history.push_back(static_cast<float>(i % 10));
    r.inserts.onTelemetry(t);
    QVariantMap d = r.inserts.panelGraphData();
    CHECK(d[k("live")].toBool() && d[k("grHistory")].toList().size() == static_cast<int>(api::kGrHistoryPoints));
    CHECK(d[k("hasGr")].toBool() && near(d[k("gr")].toReal(), 7.5) && near(d[k("in")].toReal(), -12.0) &&
          near(d[k("out")].toReal(), -19.5));
    CHECK(d[k("spectrumPre")].toList().isEmpty());

    r.inserts.openPanel(0, 0);
    api::PluginTelemetry s = frame_for(r.eq, 1);
    s.meter_mask = 0b11;
    s.meters = {-14.0f, -13.0f};
    s.curves = {std::vector<float>(128, 0.0f)};
    s.spectrum_pre.assign(api::kSpectrumBins, -60.0f);
    s.spectrum_post.assign(api::kSpectrumBins, -50.0f);
    r.inserts.onTelemetry(s);
    d = r.inserts.panelGraphData();
    CHECK(d[k("spectrumPre")].toList().size() == static_cast<int>(api::kSpectrumBins) &&
          d[k("spectrumPost")].toList().size() == static_cast<int>(api::kSpectrumBins));
    // The frames stop: nothing is drawn from the last one.
    r.now += 2'000'000'000ull;
    r.inserts.onFrame(EngineFrame{}, true);
    d = r.inserts.panelGraphData();
    CHECK(!d[k("live")].toBool() && d[k("spectrumPost")].toList().isEmpty());
    std::printf("  graph data: ok\n");
    return 0;
}

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems())
        if (QQuickItem* f = named(c, name)) return f;
    return nullptr;
}

QQuickItem* node_item(QQuickItem* item, int number) {
    if (item->property("band").isValid() && item->property("band").toMap().value(k("number")).toInt() == number &&
        item->width() == 24) {
        return item;
    }
    for (QQuickItem* c : item->childItems())
        if (QQuickItem* f = node_item(c, number)) return f;
    return nullptr;
}

int32_t index_of(const api::PluginInfo& p, const char* key) {
    for (const api::PluginParam& q : p.params) {
        if (q.key == key) return static_cast<int32_t>(q.index);
    }
    return -1;
}

int wire_nodes() {
    Rig r;
    CHECK(r.connect_with_eq_and_comp());
    const api::PluginInfo& eq = r.inserts.controller().plugins()[kEq];
    r.inserts.openPanel(0, 0);
    CHECK(r.inserts.panelNodes().size() == 4);   // the guess, before any frame

    // One band node, driving b1's parameters, reported inactive.
    api::PluginGraphNode band;
    band.kind = static_cast<uint32_t>(api::PluginNodeKind::Band);
    band.x_param = index_of(eq, "b1_freq");
    band.y_param = index_of(eq, "b1_gain");
    band.q_param = index_of(eq, "b1_q");
    band.on_param = index_of(eq, "b1_on");
    band.active = false;
    CHECK(band.x_param >= 0 && band.y_param >= 0);
    api::PluginTelemetry t = frame_for(r.eq, 1);
    t.nodes = {band};
    r.inserts.onTelemetry(t);
    CHECK(r.inserts.panelNodes().size() == 1);
    CHECK(r.node(1)[k("bypassed")].toBool() && r.node(1)[k("hasQ")].toBool() && r.node(1)[k("hasGain")].toBool());
    r.inserts.graphNodeMove(1, 1000, 6);
    r.inserts.graphNodeEnd();
    CHECK(near(r.value("b1_freq"), 1000) && near(r.value("b1_gain"), 6));

    // A frame without nodes after one with: the handles stay the plugin's.
    r.inserts.onTelemetry(frame_for(r.eq, 2));
    CHECK(r.inserts.panelNodes().size() == 1);

    // A ceiling node is the transfer graph's handle even when no parameter
    // is keyed "threshold"; without nodes such a plugin has none.
    const api::PluginInfo& comp = r.inserts.controller().plugins()[kComp];
    api::PluginInfo renamed = comp;
    for (api::PluginParam& p : renamed.params) {
        // The fake catalog keys its parameters by index; the name says which.
        if (p.name == "Threshold") p.key = p.name = "ceiling";
    }
    CHECK(graph_threshold(renamed).threshold == nullptr);
    api::PluginGraphNode ceiling;
    ceiling.kind = static_cast<uint32_t>(api::PluginNodeKind::Ceiling);
    ceiling.y_param = index_of(renamed, "ceiling");
    const GraphThreshold wt = graph_threshold_from_nodes(renamed, {ceiling});
    CHECK(wt.threshold != nullptr && wt.threshold->key == "ceiling");
    CHECK(graph_bands_from_nodes(renamed, {ceiling}).empty());

    r.inserts.openPanel(0, 1);
    api::PluginGraphNode thr;
    thr.kind = static_cast<uint32_t>(api::PluginNodeKind::Threshold);
    thr.x_param = static_cast<int32_t>(comp.params[0].index);
    api::PluginTelemetry c = frame_for(r.comp, 1);
    c.nodes = {thr};
    r.inserts.onTelemetry(c);
    CHECK(r.inserts.panelThreshold()[k("available")].toBool());
    return 0;
}

int qml() {
    Rig r;
    CHECK(r.connect_with_eq_and_comp());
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

    // Empty: no frame yet, the views draw their message and no node.
    r.inserts.openPanel(0, 0);
    QCoreApplication::processEvents();
    QQuickItem* root = view.rootObject();
    QQuickItem* fr = named(root, k("frequencyResponse"));
    // No frame yet: the graph takes no room (the panel says it is waiting).
    CHECK(fr != nullptr && !fr->isVisible() && fr->height() == 0);
    CHECK(r.inserts.graphsVisible());   // the panel is on screen, so it is watched
    CHECK(node_item(fr, 2) != nullptr && !node_item(fr, 2)->isVisible());

    // Live: a curve and a spectrum.
    api::PluginTelemetry s = frame_for(r.eq, 1);
    s.meter_mask = 0b11;
    s.meters = {-14.0f, -13.0f};
    s.curves = {std::vector<float>(128, 0.0f)};
    s.spectrum_pre.assign(api::kSpectrumBins, -60.0f);
    s.spectrum_post.assign(api::kSpectrumBins, -50.0f);
    r.inserts.onTelemetry(s);
    QCoreApplication::processEvents();
    QQuickItem* n2 = node_item(fr, 2);
    CHECK(n2 != nullptr && n2->isVisible());
    // The node keeps its press: the panel scrolls, and a vertical drag (the gain)
    // must not be taken by the scroll. It is lettered with the band's tag.
    QQuickItem* area = named(n2, k("graphNodeArea"));
    CHECK(area != nullptr && area->property("preventStealing").toBool());
    QQuickItem* tag = named(n2, k("graphNodeTag"));
    CHECK(tag != nullptr && tag->property("text").toString() == k("B1"));
    // The plot is as tall as the bands' gain goes (24 dB here), not a fixed 18.
    CHECK(near(fr->property("dbRange").toReal(), 24));
    // A key per band under the plot; the picked band's node lies over the others.
    QQuickItem* key1 = named(root, k("frequencyBandKey_1"));
    CHECK(key1 != nullptr && key1->isVisible() && named(root, k("frequencyBandKey_4")) != nullptr);
    CHECK(node_item(fr, 1)->z() == 0);
    fr->setProperty("selected", 1);
    QCoreApplication::processEvents();
    CHECK(node_item(fr, 1)->z() == 1 && n2->z() == 0);
    fr->setProperty("selected", 0);

    // A mouse drag of node 2 in the real panel moves its band.
    const QPointF from = n2->mapToScene(QPointF(12, 12));
    QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, from.toPoint());
    QTest::mouseMove(&view, (from + QPointF(30, -20)).toPoint());
    QTest::mouseMove(&view, (from + QPointF(60, -30)).toPoint());
    CHECK(r.value("b1_freq") > 500.0f && r.value("b1_gain") > -4.0f);
    QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, (from + QPointF(60, -30)).toPoint());
    r.settle();
    CHECK(r.doc.snapshot().mix.find_insert(r.eq) != nullptr);

    // Stale: the frames stopped; the panel says so and keeps drawing.
    r.now += 2'000'000'000ull;
    r.inserts.onFrame(EngineFrame{}, true);
    QCoreApplication::processEvents();
    CHECK(r.inserts.panelGraphData()[k("spectrumPost")].toList().isEmpty());

    // The dynamics panel: transfer curve, meter and history, no node.
    r.inserts.openPanel(0, 1);
    api::PluginTelemetry t = frame_for(r.comp, 1);
    t.meter_mask = 0b111;
    t.meters = {7.5f, -12.0f, -19.5f};
    t.curves = {std::vector<float>(128, -30.0f)};
    t.gr_history.assign(api::kGrHistoryPoints, 6.0f);
    r.now = 5'000'000'000ull;
    r.inserts.onTelemetry(t);
    QCoreApplication::processEvents();
    QQuickItem* hist = named(root, k("grHistory"));
    CHECK(named(root, k("transferCurve")) != nullptr && named(root, k("grMeter")) != nullptr);
    CHECK(hist != nullptr && hist->isVisible() && hist->property("history").toList().size() == 120);
    CHECK(!named(root, k("frequencyResponse"))->isVisible());
    // Closed: no longer shown, so no longer watched.
    r.inserts.closePanel();
    QCoreApplication::processEvents();
    CHECK(!r.inserts.graphsVisible());
    std::printf("  qml: ok\n");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (bands_and_nodes() != 0) return 1;
    if (drag_wheel_toggle_reset() != 0) return 1;
    if (threshold_handle() != 0) return 1;
    if (watch_lifecycle() != 0) return 1;
    if (graph_data() != 0) return 1;
    if (wire_nodes() != 0) return 1;
    if (qml() != 0) return 1;
    std::printf("ui response graphs: all checks passed\n");
    return 0;
}
