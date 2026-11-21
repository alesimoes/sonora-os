// SPDX-License-Identifier: GPL-3.0-or-later
//
// The banded (multiband) panel, ADR-0308 and docs/design/multiband-faceplate.md,
// against FakeEngine's banded plug-in (a catalog entry that declares layout
// kind Bands, extended here with the solo, bypass and ratio parameters the
// native plug-in has):
//   view model   4 and 3 bands: order, names, Hz spans, colour slots, crossover
//                texts; no entry for a band that is not active; the band
//                meters and the response curve are not also drawn by the
//                generic telemetry; a plug-in with no layout stays generic
//   crossovers   dragged, stepped, typed or reset, they keep a third of an
//                octave from each other and inside their own range, and a
//                typed value that cannot be taken is refused with the reason
//   panel        offscreen at 456, 640 and 720 dp: four columns left to right
//                named LOW .. HIGH, the same colour on region, header, knob
//                and gain-reduction bar, no object for a hidden band, S and B
//                write the right parameter, a handle dragged past its
//                neighbour stops against it, the columns scroll when they do
//                not fit and the strip stays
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

#include "band_text.h"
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
#include "theme.h"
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
#define CHECK_AT(cond, what)                                                                          \
    do {                                                                                              \
        if (!(cond)) {                                                                                \
            std::fprintf(stderr, "FAIL %s:%d: %s  [%s]\n", __FILE__, __LINE__, #cond, (what).c_str()); \
            return 1;                                                                                 \
        }                                                                                             \
    } while (0)

namespace {

QString k(const char* s) { return QString::fromLatin1(s); }
QString nm(const char* prefix, int i) { return k(prefix) + QString::number(i); }

api::PluginParam toggle(const std::string& key, const std::string& name) {
    api::PluginParam p;
    p.key = key;
    p.name = name;
    p.min = 0.0f;
    p.max = 1.0f;
    p.flags = api::kParamAutomatable | api::kParamToggle;
    p.steps = 2;
    p.labels = {"Off", "On"};
    p.widget = static_cast<uint32_t>(api::PluginWidget::Switch);
    return p;
}

api::PluginParam knob(const std::string& key, const std::string& name, float lo, float hi, float def,
                      const char* unit) {
    api::PluginParam p;
    p.key = key;
    p.name = name;
    p.min = lo;
    p.max = hi;
    p.default_value = def;
    p.flags = api::kParamAutomatable;
    p.unit = unit;
    p.widget = static_cast<uint32_t>(api::PluginWidget::Knob);
    return p;
}

// The fake's banded plug-in with the rest of a band's parameters, and a
// global one.
api::PluginInfo banded() {
    api::PluginInfo p = api::testing::fake_band_plugin();
    for (int b = 1; b <= 4; ++b) {
        const std::string n = std::to_string(b);
        p.params.push_back(knob("b" + n + "_ratio", "Band " + n + " ratio", 1.0f, 20.0f, 2.0f, ":1"));
        p.params.push_back(toggle("b" + n + "_solo", "Band " + n + " solo"));
        p.params.push_back(toggle("b" + n + "_bypass", "Band " + n + " bypass"));
    }
    p.params.push_back(knob("out_gain", "Output", -12.0f, 12.0f, 0.0f, "dB"));
    for (uint32_t i = 0; i < p.params.size(); ++i) p.params[i].index = i;
    return p;
}

// A plug-in that declares nothing: the generic panel.
api::PluginInfo plain() {
    api::PluginInfo p;
    p.format = api::PluginFormat::Lv2;
    p.id = "urn:sonora:test:plain";
    p.name = "Plain";
    p.vendor = "Sonora";
    p.version = "1.0.0";
    p.inputs = p.outputs = 2;
    p.params.push_back(knob("gain", "Gain", -12.0f, 12.0f, 0.0f, "dB"));
    return p;
}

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
    MemoryPanelSettings settings;
    QTemporaryDir dir;
    uint64_t now = 5'000'000'000ull;
    model::Id band = kNoId, flat = kNoId;

    static api::testing::FakeEngine::Config config() {
        api::testing::FakeEngine::Config c;
        c.tracks = 2;
        c.plugins = {banded(), plain()};
        return c;
    }

    Rig() {
        session.setSessionsDir(dir.path());
        inserts.setPanelSettings(&settings);
        inserts.setClock([this] { return now; });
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
        router.prepare({});
    }

    bool connect() {
        std::string error, why;
        if (!engine.connect(error)) return false;
        settle();
        if (!inserts.controller().add(0, 0, 0, why) || !inserts.controller().add(0, 1, 1, why)) return false;
        settle();
        band = inserts.controller().slot(0, 0).insert;
        flat = inserts.controller().slot(0, 1).insert;
        return doc.synced() && band != kNoId && flat != kNoId;
    }
    void settle() {
        for (int i = 0; i < 8; ++i) shell.tick();
    }
    QVariantMap bands() { return inserts.panelBands(); }
    QVariantList columns() { return bands().value(k("columns")).toList(); }
    QVariantList crossovers() { return bands().value(k("crossovers")).toList(); }
    double hz(int i) { return crossovers().at(i).toMap().value(k("hz")).toDouble(); }
    void bands_are(int step) {   // the count choice: step 0 is 3 bands, 1 is 4
        inserts.paramStep(k("bands"), step);
        settle();
    }
};

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems())
        if (QQuickItem* f = named(c, name)) return f;
    return nullptr;
}

void collect(QQuickItem* item, const QString& prefix, std::vector<QQuickItem*>& out) {
    if (item->objectName().startsWith(prefix)) out.push_back(item);
    for (QQuickItem* c : item->childItems()) collect(c, prefix, out);
}

int count_named(QQuickItem* root, const char* prefix) {
    std::vector<QQuickItem*> found;
    collect(root, k(prefix), found);
    return static_cast<int>(found.size());
}

QRectF rect_in(QQuickItem* root, QQuickItem* item) {
    return item->mapRectToItem(root, QRectF(0, 0, item->width(), item->height()));
}

QPoint centre(QQuickItem* i) { return i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint(); }

QColor rgb_of(QQuickItem* item, const char* property = "color") {
    QColor c = item->property(property).value<QColor>();
    c.setAlpha(255);
    return c;
}

QColor band_colour(int slot) { return QColor::fromRgba(theme::kBandColours[slot]); }

struct Scene {
    Rig r;
    QQuickView view;
    QQuickItem* root = nullptr;
    bool open() {
        if (!r.connect()) return false;
        view.resize(1280, 1000);
        view.setInitialProperties({{k("shell"), QVariant::fromValue(&r.shell)},
                                   {k("session"), QVariant::fromValue(&r.session)},
                                   {k("inserts"), QVariant::fromValue(&r.inserts)},
                                   {k("mixer"), QVariant::fromValue(&r.mixer)}});
        view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
        for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
        if (view.status() != QQuickView::Ready) return false;
        r.session.setWindow(k("mix"));
        view.show();
        if (!QTest::qWaitForWindowExposed(&view)) return false;
        root = view.rootObject();
        return true;
    }
    void polish() {
        r.settle();
        QCoreApplication::processEvents();
        view.grabWindow();
        QCoreApplication::processEvents();
        view.grabWindow();
    }
    void show_panel(int slot, int width) {
        r.inserts.openPanel(0, slot);
        r.inserts.setPanelWidth(width);
        polish();
    }
    // One gain-reduction frame for the banded insert.
    void gain_reduction(float b1, float b2, float b3, float b4) {
        api::PluginTelemetry t;
        t.insert = r.band;
        t.sequence = ++seq;
        t.meter_mask = 0b1111;
        t.meters = {b1, b2, b3, b4};
        t.curves = {std::vector<float>(128, -6.0f)};
        r.now += 1'000'000ull;
        r.inserts.onTelemetry(t);
        polish();
    }
    uint32_t seq = 0;
};

// The fake's Fake catalog index 0 is the banded plug-in; this reads what the
// insert model publishes for it.
int view_model_four_and_three(Rig& r) {
    r.inserts.openPanel(0, 0);
    QCoreApplication::processEvents();
    QVariantMap b = r.bands();
    CHECK(b.value(k("active")).toBool() && b.value(k("count")).toInt() == 4);
    const QVariantList cols = r.columns();
    CHECK(cols.size() == 4 && r.crossovers().size() == 3);
    const char* names[] = {"LOW", "LOW-MID", "HIGH-MID", "HIGH"};
    const char* spans[] = {"20-150 Hz", "150 Hz-1.0 kHz", "1.0-5.0 kHz", "5.0-20 kHz"};
    for (int i = 0; i < 4; ++i) {
        const QVariantMap c = cols.at(i).toMap();
        CHECK(c.value(k("index")).toInt() == i);
        CHECK(c.value(k("name")).toString() == k(names[i]));
        CHECK(c.value(k("span")).toString() == k(spans[i]));
        CHECK(c.value(k("slot")).toInt() == i);
        CHECK(c.value(k("prefix")).toString() == k(("b" + std::to_string(i + 1)).c_str()));
    }
    const char* texts[] = {"150 Hz", "1.0 kHz", "5.0 kHz"};
    for (int i = 0; i < 3; ++i) CHECK(r.crossovers().at(i).toMap().value(k("text")).toString() == k(texts[i]));

    // The band meters and the curve are the panel's own, not the telemetry's.
    for (const QVariant& m : r.inserts.panelMeters()) CHECK(!m.toMap().value(k("id")).toString().endsWith(k("_gr")));
    CHECK(r.inserts.panelCurves().isEmpty());
    CHECK(r.inserts.panelGraphKind() == k("none"));
    // The global section holds what no band or crossover owns, the count among it.
    const QVariantList globals = r.inserts.panelBandGlobals();
    CHECK(globals.size() == 1);
    bool has_bands = false, has_out = false, has_band_param = false;
    for (const QVariant& p : globals.at(0).toMap().value(k("params")).toList()) {
        const QString key = p.toMap().value(k("key")).toString();
        has_bands |= key == k("bands");
        has_out |= key == k("out_gain");
        has_band_param |= key.startsWith(k("b")) && key.contains(k("_"));
        CHECK(!key.startsWith(k("x")));
    }
    CHECK(has_bands && has_out && !has_band_param);

    // Three bands: LOW / MID / HIGH, no entry for the fourth, no x3.
    r.bands_are(0);
    b = r.bands();
    CHECK(b.value(k("count")).toInt() == 3);
    const QVariantList three = r.columns();
    CHECK(three.size() == 3 && r.crossovers().size() == 2);
    const char* n3[] = {"LOW", "MID", "HIGH"};
    const char* s3[] = {"20-150 Hz", "150 Hz-1.0 kHz", "1.0-20 kHz"};
    const int slot3[] = {0, 1, 3};
    for (int i = 0; i < 3; ++i) {
        const QVariantMap c = three.at(i).toMap();
        CHECK(c.value(k("name")).toString() == k(n3[i]) && c.value(k("span")).toString() == k(s3[i]));
        CHECK(c.value(k("slot")).toInt() == slot3[i]);
    }
    for (const QVariant& c : three) CHECK(c.toMap().value(k("prefix")).toString() != k("b4"));
    for (const QVariant& p : r.inserts.panelBandGlobals().at(0).toMap().value(k("params")).toList())
        CHECK(!p.toMap().value(k("key")).toString().startsWith(k("b4")));
    r.bands_are(1);
    CHECK(r.columns().size() == 4);

    // A plug-in that declares nothing keeps the generic panel.
    r.inserts.openPanel(0, 1);
    CHECK(!r.bands().value(k("active")).toBool());
    CHECK(r.inserts.panelBandGlobals().isEmpty());
    CHECK(!r.inserts.panelSections().isEmpty());
    std::puts("  view model: ok");
    return 0;
}

int crossovers(Rig& r) {
    r.inserts.openPanel(0, 0);
    r.bands_are(1);
    CHECK(std::fabs(r.hz(0) - 150) < 0.01 && std::fabs(r.hz(1) - 1000) < 0.01);
    // x2 dragged below x1 stops a third of an octave above it, and reaches the engine so.
    r.inserts.paramBegin();
    r.inserts.bandCrossoverSet(1, 50);
    r.inserts.paramEnd();
    CHECK(std::fabs(r.hz(1) - 150 * kBandMinRatio) < 0.01);
    r.settle();
    CHECK(std::fabs(r.fake.plugin_value(r.band, "x2") - 150 * kBandMinRatio) < 0.01);
    CHECK(std::fabs(r.hz(0) - 150) < 0.01);   // the neighbour was not pushed
    // x1 dragged up against it stops below it.
    r.inserts.bandCrossoverSet(0, 5000);
    CHECK(r.hz(0) <= r.hz(1) / kBandMinRatio + 0.01 && r.hz(0) >= 149.9);
    // Its own range holds: x1 starts at 40 Hz.
    r.inserts.bandCrossoverReset(1);
    CHECK(std::fabs(r.hz(1) - 1000) < 0.01);
    r.inserts.bandCrossoverSet(0, 1);
    CHECK(std::fabs(r.hz(0) - 40) < 0.01);
    r.inserts.bandCrossoverReset(0);
    CHECK(std::fabs(r.hz(0) - 150) < 0.01);

    // Keyboard: a twelfth of an octave, then the limits.
    r.inserts.bandCrossoverStep(1, 1.0 / 12.0);
    CHECK(std::fabs(r.hz(1) - 1000 * std::pow(2.0, 1.0 / 12.0)) < 0.05);
    r.inserts.bandCrossoverLimit(1, false);
    CHECK(std::fabs(r.hz(1) - 150 * kBandMinRatio) < 0.01);
    r.inserts.bandCrossoverLimit(1, true);
    CHECK(std::fabs(r.hz(1) - 5000 / kBandMinRatio) < 0.05);
    r.inserts.bandCrossoverReset(1);

    // Typed: taken, refused with its reason, or not a frequency.
    CHECK(r.inserts.bandCrossoverType(0, k("120")).isEmpty());
    CHECK(std::fabs(r.hz(0) - 120) < 0.01);
    CHECK(r.inserts.bandCrossoverType(0, k("1.2k")).startsWith(k("Out of reach")));
    CHECK(std::fabs(r.hz(0) - 120) < 0.01);   // refused: nothing moved
    CHECK(r.inserts.bandCrossoverType(0, k("loud")).startsWith(k("Type a frequency")));
    CHECK(r.inserts.bandCrossoverType(1, k("100")).startsWith(k("Out of reach")));   // under x1 and its third of an octave
    CHECK(r.inserts.bandCrossoverType(1, k("2 kHz")).isEmpty() && std::fabs(r.hz(1) - 2000) < 0.01);
    // A crossover that does not exist is refused, not ignored.
    CHECK(!r.inserts.bandCrossoverType(7, k("100")).isEmpty());
    r.bands_are(0);
    CHECK(!r.inserts.bandCrossoverType(2, k("8k")).isEmpty());   // x3 is not active with 3 bands
    std::puts("  crossovers: ok");
    return 0;
}

int panel(Scene& s, int width, int expected_bands) {
    const std::string label = "width " + std::to_string(width) + ", " + std::to_string(expected_bands) + " bands";
    s.r.inserts.openPanel(0, 0);
    s.r.bands_are(expected_bands == 4 ? 1 : 0);
    s.show_panel(0, width);
    QQuickItem* root = s.root;
    QQuickItem* loader = named(root, k("insertBandPanel"));
    CHECK_AT(loader != nullptr && loader->isVisible(), label);

    // One column per active band, left to right in frequency order, and none for a hidden one.
    CHECK_AT(count_named(root, "bandColumn_") == expected_bands, label);
    CHECK_AT(count_named(root, "bandRegion_") == expected_bands, label);
    CHECK_AT(count_named(root, "bandHandle_") == expected_bands - 1, label);
    CHECK_AT(named(root, k("bandColumn_" + QString::number(expected_bands))) == nullptr, label);
    CHECK_AT(named(root, k("bandHandle_" + QString::number(expected_bands - 1))) == nullptr, label);
    const QVariantList cols = s.r.columns();
    double last_x = -1;
    for (int i = 0; i < expected_bands; ++i) {
        QQuickItem* column = named(root, nm("bandColumn_", i));
        QQuickItem* name = named(root, nm("bandName_", i));
        QQuickItem* span = named(root, nm("bandSpan_", i));
        CHECK_AT(column != nullptr && name != nullptr && span != nullptr, label);
        const QVariantMap c = cols.at(i).toMap();
        CHECK_AT(name->property("text").toString() == c.value(k("name")).toString(), label);
        CHECK_AT(span->property("text").toString() == c.value(k("span")).toString(), label);
        const double x = column->mapToItem(root, QPointF(0, 0)).x();
        CHECK_AT(x > last_x, label);
        last_x = x;
        // The same hue on the region, the header and the knob accent.
        const QColor hue = band_colour(c.value(k("slot")).toInt());
        QQuickItem* region = named(root, nm("bandRegion_", i));
        QQuickItem* fill = region->childItems().at(0);
        CHECK_AT(rgb_of(fill) == hue && std::fabs(fill->property("color").value<QColor>().alphaF() - theme::kBandFillAlpha) < 0.01,
                 label);
        CHECK_AT(rgb_of(named(root, nm("bandHeader_", i))) == hue, label);
        std::vector<QQuickItem*> knobs;
        collect(column, nm("bandKnob_", i) + k("_"), knobs);
        CHECK_AT(!knobs.empty(), label);
        CHECK_AT(rgb_of(knobs.front(), "accent") == hue, label);
    }
    // The bypassed or hidden band has nothing in the global row: Output is there.
    CHECK_AT(named(root, k("param_out_gain")) != nullptr, label);
    CHECK_AT(named(root, k("param_b1_thr")) == nullptr && named(root, k("param_x1")) == nullptr, label);

    // Fit: 640 and 720 hold the columns; the default width scrolls them and the strip stays.
    QQuickItem* flick = named(root, k("bandColumns"));
    QQuickItem* strip = named(root, k("bandStrip"));
    CHECK_AT(flick != nullptr && strip != nullptr, label);
    const double need = flick->property("contentWidth").toDouble();
    const bool scrolls = need > flick->width() + 0.5;
    const double min_need = expected_bands * theme::kBandColumnMin + 8.0 * (expected_bands - 1);
    CHECK_AT(scrolls == (min_need > flick->width() + 0.5), label);
    if (width >= 640) CHECK_AT(!scrolls, label);
    if (scrolls) {
        CHECK_AT(named(root, k("bandScrollBar"))->isVisible(), label);
        for (QQuickItem* p = strip->parentItem(); p != nullptr; p = p->parentItem()) CHECK_AT(p != flick, label);   // the strip stays
    } else {
        QQuickItem* last = named(root, nm("bandColumn_", expected_bands - 1));
        CHECK_AT(rect_in(root, last).right() <= rect_in(root, flick).right() + 0.5, label);
    }
    QQuickItem* column0 = named(root, k("bandColumn_0"));
    CHECK_AT(column0->width() >= theme::kBandColumnMin - 0.5 && column0->width() <= theme::kBandColumnMax + 0.5, label);
    return 0;
}

int panel_all(Scene& s) {
    for (int w : {456, 640, 720}) {
        if (panel(s, w, 4) != 0 || panel(s, w, 3) != 0) return 1;
    }
    std::puts("  panel: ok");
    return 0;
}

int solo_bypass_and_gain_reduction(Scene& s) {
    s.r.inserts.openPanel(0, 0);
    s.r.bands_are(1);
    s.show_panel(0, 720);
    QQuickItem* root = s.root;
    QQuickItem* solo = named(root, k("bandSolo_1"));
    QQuickItem* byp = named(root, k("bandBypass_2"));
    CHECK(solo != nullptr && solo->isVisible() && byp != nullptr && byp->isVisible());
    CHECK(s.r.fake.plugin_value(s.r.band, "b2_solo") == 0.0f);
    QTest::mouseClick(&s.view, Qt::LeftButton, Qt::NoModifier, centre(solo));
    s.polish();
    // Solo on band 2 is b2_solo and nothing else; the column shows it.
    CHECK(s.r.fake.plugin_value(s.r.band, "b2_solo") == 1.0f);
    CHECK(s.r.fake.plugin_value(s.r.band, "b1_solo") == 0.0f && s.r.fake.plugin_value(s.r.band, "b3_solo") == 0.0f);
    CHECK(s.r.columns().at(1).toMap().value(k("solo")).toMap().value(k("on")).toBool());
    CHECK(solo->property("active").toBool());
    // The others' headers dim to the band colour at the dim alpha.
    QQuickItem* h0 = named(root, k("bandHeader_0"));
    CHECK(std::fabs(h0->property("color").value<QColor>().alphaF() - theme::kBandDimAlpha) < 0.01);
    QQuickItem* h1 = named(root, k("bandHeader_1"));
    CHECK(h1->property("color").value<QColor>().alpha() == 255);
    QTest::mouseClick(&s.view, Qt::LeftButton, Qt::NoModifier, centre(solo));
    s.polish();
    CHECK(s.r.fake.plugin_value(s.r.band, "b2_solo") == 0.0f);

    // Bypass on band 3 greys its own header and writes b3_bypass.
    QTest::mouseClick(&s.view, Qt::LeftButton, Qt::NoModifier, centre(byp));
    s.polish();
    CHECK(s.r.fake.plugin_value(s.r.band, "b3_bypass") == 1.0f && s.r.fake.plugin_value(s.r.band, "b2_bypass") == 0.0f);
    CHECK(named(root, k("bandHeader_2"))->property("color").value<QColor>() == QColor::fromRgba(theme::kRaised));
    QTest::mouseClick(&s.view, Qt::LeftButton, Qt::NoModifier, centre(byp));
    s.polish();

    // Gain reduction: the bar, its value, in the band's colour; band 4 is 0.
    CHECK(named(root, k("bandGrText_0"))->property("text").toString() == k("--"));   // no frame yet: no bar, no zero
    s.gain_reduction(6.0f, 0.0f, 12.0f, 30.0f);
    CHECK(named(root, k("bandGrText_0"))->property("text").toString() == k("-6.0 dB"));
    CHECK(named(root, k("bandGrText_1"))->property("text").toString() == k("0.0 dB"));
    CHECK(named(root, k("bandGrText_2"))->property("text").toString() == k("-12.0 dB"));
    std::vector<QQuickItem*> fills;
    collect(root, k("bandGrFill"), fills);
    CHECK(fills.size() == 4);
    CHECK(std::fabs(fills[0]->height() - (6.0 / 24.0 * theme::kBandGrHeight - 2)) < 1.0);
    CHECK(fills[1]->height() < 1.0);
    CHECK(std::fabs(fills[2]->height() - (12.0 / 24.0 * theme::kBandGrHeight - 2)) < 1.0);
    for (int i = 0; i < 4; ++i) CHECK(rgb_of(fills[static_cast<std::size_t>(i)]) == band_colour(i));
    // Past the range the bar clamps.
    CHECK(fills[3]->height() <= theme::kBandGrHeight);
    std::puts("  solo, bypass, gain reduction: ok");
    return 0;
}

int handles(Scene& s) {
    s.r.inserts.openPanel(0, 0);
    s.r.bands_are(1);
    s.show_panel(0, 720);
    QQuickItem* root = s.root;
    QQuickItem* h0 = named(root, k("bandHandle_0"));
    QQuickItem* h1 = named(root, k("bandHandle_1"));
    CHECK(h0 != nullptr && h1 != nullptr);
    CHECK(h0->width() >= theme::kBandHandleHit && h0->height() >= theme::kBandStripHeight - 0.5);
    QQuickItem* strip = named(root, k("bandStrip"));
    // A handle sits where its frequency is on the log axis.
    const double w = strip->width();
    CHECK(std::fabs(h0->x() + h0->width() / 2 - w * std::log(150.0 / 20.0) / std::log(1000.0)) < 1.0);

    // Drag x2 far to the left of x1: it stops a third of an octave above it.
    const QPoint from = centre(h1);
    const QPoint to(static_cast<int>(strip->mapToScene(QPointF(h0->x() - 60, 0)).x()), from.y());
    QTest::mousePress(&s.view, Qt::LeftButton, Qt::NoModifier, from);
    QTest::mouseMove(&s.view, QPoint((from.x() + to.x()) / 2, from.y()));
    QTest::mouseMove(&s.view, to);
    s.polish();
    CHECK(std::fabs(s.r.hz(1) - 150 * kBandMinRatio) < 0.5);
    CHECK(std::fabs(s.r.hz(0) - 150) < 0.01);   // x1 was not pushed
    QTest::mouseRelease(&s.view, Qt::LeftButton, Qt::NoModifier, to);
    s.polish();
    CHECK(std::fabs(s.r.fake.plugin_value(s.r.band, "x2") - 150 * kBandMinRatio) < 0.5);
    // The handle sits on the clamped value, not at the pointer.
    CHECK(std::fabs(h1->x() + h1->width() / 2 - w * std::log(s.r.hz(1) / 20.0) / std::log(1000.0)) < 1.0);

    // The keyboard: focus, then Right steps a twelfth of an octave.
    const double before = s.r.hz(1);
    h1->forceActiveFocus();
    QTest::keyClick(&s.view, Qt::Key_Right);
    s.polish();
    CHECK(std::fabs(s.r.hz(1) - before * std::pow(2.0, 1.0 / 12.0)) < 0.5);
    QTest::keyClick(&s.view, Qt::Key_Home);
    CHECK(std::fabs(s.r.hz(1) - 150 * kBandMinRatio) < 0.5);

    // The Hz value is a field: a typed value out of reach stays open with the reason.
    QQuickItem* pill = named(root, k("bandHz_1"));
    QQuickItem* field = named(root, k("bandHzField_1"));
    CHECK(pill != nullptr && field != nullptr && !field->isVisible());
    QTest::mouseClick(&s.view, Qt::LeftButton, Qt::NoModifier, centre(pill));
    s.polish();
    CHECK(field->isVisible());
    field->setProperty("text", k("50"));
    QMetaObject::invokeMethod(field, "accepted");
    s.polish();
    QQuickItem* problem = named(root, k("bandHzProblem_1"));
    CHECK(problem != nullptr && problem->isVisible() && field->isVisible());
    field->setProperty("text", k("2k"));
    QMetaObject::invokeMethod(field, "accepted");
    s.polish();
    CHECK(!field->isVisible() && std::fabs(s.r.hz(1) - 2000) < 0.5);
    std::puts("  handles: ok");
    return 0;
}

int generic_panel_stays(Scene& s) {
    s.show_panel(1, 456);
    CHECK(named(s.root, k("insertBandPanel")) == nullptr || !named(s.root, k("insertBandPanel"))->isVisible());
    CHECK(count_named(s.root, "bandColumn_") == 0);
    CHECK(named(s.root, k("param_gain")) != nullptr);
    std::puts("  generic panel: ok");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    {
        Rig r;
        if (!r.connect()) {
            std::fprintf(stderr, "FAIL: the rig did not connect\n");
            return 1;
        }
        if (view_model_four_and_three(r) != 0) return 1;
        if (crossovers(r) != 0) return 1;
    }
    {
        Scene s;
        if (!s.open()) {
            std::fprintf(stderr, "FAIL: the window did not open\n");
            return 1;
        }
        if (panel_all(s) != 0) return 1;
        if (solo_bypass_and_gain_reduction(s) != 0) return 1;
        if (handles(s) != 0) return 1;
        if (generic_panel_stays(s) != 0) return 1;
    }
    std::puts("PASS ui_multiband_panel");
    return 0;
}
