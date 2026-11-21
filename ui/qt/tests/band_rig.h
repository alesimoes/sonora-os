// SPDX-License-Identifier: GPL-3.0-or-later
//
// The rig of the banded panel's tests: FakeEngine with a banded plug-in (the
// fake's, extended with the solo, bypass and ratio parameters the native
// plug-in has) and a plain one, the insert model on it, and the real window.
#pragma once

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

namespace band_rig {

inline QString k(const char* s) { return QString::fromLatin1(s); }
inline QString nm(const char* prefix, int i) { return k(prefix) + QString::number(i); }

inline api::PluginParam toggle(const std::string& key, const std::string& name) {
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

inline api::PluginParam knob(const std::string& key, const std::string& name, float lo, float hi, float def,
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
inline api::PluginInfo banded() {
    api::PluginInfo p = api::testing::fake_band_plugin();
    for (int b = 1; b <= 4; ++b) {
        const std::string n = std::to_string(b);
        p.params.push_back(knob("b" + n + "_ratio", "Band " + n + " ratio", 1.0f, 20.0f, 2.0f, ":1"));
        p.params.push_back(toggle("b" + n + "_solo", "Band " + n + " solo"));
        p.params.push_back(toggle("b" + n + "_bypass", "Band " + n + " bypass"));
    }
    // Mono: the engine refuses a stereo plug-in on a mono track, and the rig's tracks are mono.
    p.inputs = p.outputs = 1;
    p.params.push_back(knob("out_gain", "Output", -12.0f, 12.0f, 0.0f, "dB"));
    for (uint32_t i = 0; i < p.params.size(); ++i) p.params[i].index = i;
    return p;
}

// A plug-in that declares nothing: the generic panel.
inline api::PluginInfo plain() {
    api::PluginInfo p;
    p.format = api::PluginFormat::Lv2;
    p.id = "urn:sonora:test:plain";
    p.name = "Plain";
    p.vendor = "Sonora";
    p.version = "1.0.0";
    p.inputs = p.outputs = 1;
    p.params.push_back(knob("gain", "Gain", -12.0f, 12.0f, 0.0f, "dB"));
    return p;
}

// The fake reports NaN for a parameter nobody wrote yet: that is off, the
// same as a written 0.
inline bool is_off(float v) { return !(v > 0.5f); }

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

inline QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems())
        if (QQuickItem* f = named(c, name)) return f;
    return nullptr;
}

inline void collect(QQuickItem* item, const QString& prefix, std::vector<QQuickItem*>& out) {
    if (item->objectName().startsWith(prefix)) out.push_back(item);
    for (QQuickItem* c : item->childItems()) collect(c, prefix, out);
}

inline int count_named(QQuickItem* root, const char* prefix) {
    std::vector<QQuickItem*> found;
    collect(root, k(prefix), found);
    return static_cast<int>(found.size());
}

inline QRectF rect_in(QQuickItem* root, QQuickItem* item) {
    return item->mapRectToItem(root, QRectF(0, 0, item->width(), item->height()));
}

inline QPoint centre(QQuickItem* i) { return i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint(); }

inline QColor rgb_of(QQuickItem* item, const char* property = "color") {
    QColor c = item->property(property).value<QColor>();
    c.setAlpha(255);
    return c;
}

inline QColor band_colour(int slot) { return QColor::fromRgba(theme::kBandColours[slot]); }

struct PanelScene {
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


}  // namespace band_rig
