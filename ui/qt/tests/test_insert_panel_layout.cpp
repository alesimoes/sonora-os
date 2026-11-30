// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Insert panel's layout (ui.insert_panel_layout, ADR-0304), measured and
// not photographed. Catalogs shaped like the native plug-ins that stressed the
// old panel (the delay's two 18-value note lists, long names, long readouts,
// choices of every size), each at the narrowest, the default and the widest
// panel:
//   overlap   no two cells, headings or graph blocks intersect; a cell stays
//             in its section
//   clipping  a name is whole or carries a tooltip with its full text; a
//             readout and a drop-down label are never cut; nothing reaches
//             past the panel's width
//   height    a cell is at least as tall as what is in it
//   choices   few short labels are segments, 18 are a drop-down that sends
//             the step; the style is a pure function
//   width     the handle clamps to 360..720 and is remembered; a folded
//             section hides its cells and stays folded when the panel reopens
//   header    the actions wrap at the narrowest width, Remove asks twice, a
//             double-click on the handle restores the width, Escape closes,
//             bypass dims the controls, an unnamed section has no heading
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
#include "insert_model.h"
#include "key_router.h"
#include "mix_model.h"
#include "panel_layout.h"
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
#define CHECK_AT(cond, what)                                                                          \
    do {                                                                                              \
        if (!(cond)) {                                                                                \
            std::fprintf(stderr, "FAIL %s:%d: %s  [%s]\n", __FILE__, __LINE__, #cond, (what).c_str()); \
            return 1;                                                                                 \
        }                                                                                             \
    } while (0)

namespace {

using api::PluginParam;
constexpr float kEps = 0.6f;   // sub-pixel rounding in the layout, nothing more

QString k(const char* s) { return QString::fromLatin1(s); }

PluginParam knob(uint32_t i, const char* key, const char* name, float lo, float hi, float def, const char* unit,
                 const char* section = "") {
    PluginParam p;
    p.index = i;
    p.key = key;
    p.name = name;
    p.min = lo;
    p.max = hi;
    p.default_value = def;
    p.flags = api::kParamAutomatable;
    p.unit = unit;
    p.section = section;
    p.widget = static_cast<uint32_t>(api::PluginWidget::Knob);
    return p;
}

PluginParam fader(uint32_t i, const char* key, const char* name, const char* section = "") {
    PluginParam p = knob(i, key, name, -60.0f, 12.0f, 0.0f, "dB", section);
    p.widget = static_cast<uint32_t>(api::PluginWidget::Fader);
    return p;
}

PluginParam toggle(uint32_t i, const char* key, const char* name, const char* section = "") {
    PluginParam p = knob(i, key, name, 0.0f, 1.0f, 0.0f, "", section);
    p.flags |= api::kParamToggle;
    p.steps = 2;
    p.labels = {"Off", "On"};
    p.widget = static_cast<uint32_t>(api::PluginWidget::Switch);
    return p;
}

PluginParam choice(uint32_t i, const char* key, const char* name, std::vector<std::string> labels,
                   const char* section = "") {
    PluginParam p = knob(i, key, name, 0.0f, static_cast<float>(labels.size() - 1), 0.0f, "", section);
    p.flags |= api::kParamEnum;
    p.steps = static_cast<uint32_t>(labels.size());
    p.labels = std::move(labels);
    p.widget = static_cast<uint32_t>(api::PluginWidget::Choice);
    return p;
}

api::PluginInfo plugin(const char* id, const char* name, std::vector<PluginParam> params) {
    api::PluginInfo info;
    info.format = api::PluginFormat::Lv2;
    info.id = id;
    info.name = name;
    info.vendor = "Sonora";
    info.version = "1.0.0";
    info.inputs = info.outputs = 1;
    for (uint32_t i = 0; i < params.size(); ++i) params[i].index = i;
    info.params = std::move(params);
    return info;
}

std::vector<std::string> notes() {
    return {"1/1",   "1/2",   "1/2 dot", "1/2 trip", "1/4",   "1/4 dot", "1/4 trip", "1/8",    "1/8 dot",
            "1/8 trip", "1/16",  "1/16 dot", "1/16 trip", "1/32", "1/32 dot", "1/32 trip", "1/64",  "1/64 dot"};
}

// The delay's controls as delay.cpp declares them: the case that overlapped.
api::PluginInfo delay_like() {
    return plugin("urn:sonora:test:delay", "Delay-like",
                  {toggle(0, "sync", "Tempo sync"), knob(0, "time_l", "Time left", 1.0f, 2000.0f, 375.0f, "ms"),
                   choice(0, "note_l", "Note left", notes()), toggle(0, "link", "Link right to left"),
                   knob(0, "time_r", "Time right", 1.0f, 2000.0f, 500.0f, "ms"),
                   choice(0, "note_r", "Note right", notes()),
                   knob(0, "tempo", "Tempo (without host tempo)", 20.0f, 300.0f, 120.0f, "BPM"),
                   knob(0, "feedback", "Feedback", 0.0f, 95.0f, 35.0f, "%"),
                   toggle(0, "pingpong", "Ping-pong"), knob(0, "hpf", "Feedback high-pass", 20.0f, 2000.0f, 20.0f, "Hz"),
                   knob(0, "lpf", "Feedback low-pass", 1000.0f, 20000.0f, 20000.0f, "Hz"),
                   knob(0, "mix", "Mix", 0.0f, 100.0f, 30.0f, "%")});
}

// Sections, faders, every size of choice and names and units that run long.
api::PluginInfo wide_like() {
    return plugin("urn:sonora:test:wide", "Wide-like",
                  {knob(0, "thr", "Threshold of the detector", -60.0f, 0.0f, -20.0f, "dB", "Dynamics"),
                   knob(0, "ratio", "Ratio", 1.0f, 20.0f, 4.0f, ":1", "Dynamics"),
                   knob(0, "att", "Attack time of the compressor", 0.01f, 300.0f, 10.0f, "ms", "Dynamics"),
                   knob(0, "sub", "Sub-bass crossover frequency", 20.0f, 20000.0f, 120.0f, "Hz", "Dynamics"),
                   fader(0, "out", "Output trim", "Dynamics"),
                   choice(0, "mode", "Detector mode", {"Peak", "RMS", "Feedback"}, "Dynamics"),
                   toggle(0, "auto", "Automatic make-up gain", "Dynamics"),
                   toggle(0, "listen", "Listen to the side-chain filter", "Dynamics"),
                   choice(0, "curve", "Release curve shape",
                          {"Linear slope", "Logarithmic", "Exponential", "Program dependent", "Fixed", "Double"},
                          "Release"),
                   knob(0, "rel", "Release", 5.0f, 5000.0f, 200.0f, "ms", "Release"),
                   knob(0, "hold", "Hold", 0.0f, 500.0f, 0.0f, "ms", "Release"),
                   choice(0, "os", "Oversampling", {"Off", "2x", "4x", "8x"}, "Release"),
                   knob(0, "w", "Wet", 0.0f, 100.0f, 100.0f, "%")});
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
    model::Id delay = kNoId, wide = kNoId;

    static api::testing::FakeEngine::Config config() {
        api::testing::FakeEngine::Config c;
        c.tracks = 2;
        c.plugins = {delay_like(), wide_like()};
        return c;
    }

    Rig() {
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
        router.prepare({});
    }

    bool connect() {
        std::string error, why;
        if (!engine.connect(error)) return false;
        settle();
        if (!inserts.controller().add(0, 0, 0, why) || !inserts.controller().add(0, 1, 1, why)) return false;
        settle();
        delay = inserts.controller().slot(0, 0).insert;
        wide = inserts.controller().slot(0, 1).insert;
        return doc.synced() && delay != kNoId && wide != kNoId;
    }
    void settle() {
        for (int i = 0; i < 8; ++i) shell.tick();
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

QRectF rect_in(QQuickItem* root, QQuickItem* item) { return item->mapRectToItem(root, QRectF(0, 0, item->width(), item->height())); }

bool overlap(const QRectF& a, const QRectF& b) {
    const QRectF i = a.intersected(b);
    return i.width() > kEps && i.height() > kEps;
}

bool inside(const QRectF& inner, const QRectF& outer) {
    return inner.left() >= outer.left() - kEps && inner.right() <= outer.right() + kEps &&
           inner.top() >= outer.top() - kEps && inner.bottom() <= outer.bottom() + kEps;
}

QPoint centre(QQuickItem* i) { return i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint(); }

QQuickItem* ancestor_named(QQuickItem* item, const QString& prefix) {
    for (QQuickItem* p = item->parentItem(); p != nullptr; p = p->parentItem())
        if (p->objectName().startsWith(prefix)) return p;
    return nullptr;
}

struct Scene {
    Rig r;
    QQuickView view;
    QQuickItem* root = nullptr;
    bool open() {
        if (!r.connect()) return false;
        view.resize(1280, 900);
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
    void show_panel(int slot, int width) {
        r.inserts.openPanel(0, slot);
        r.inserts.setPanelWidth(width);
        QCoreApplication::processEvents();
        view.grabWindow();   // polish: Flow and Column take their places lazily
        QCoreApplication::processEvents();
        view.grabWindow();
    }
};

int pure_style() {
    const std::vector<std::string> five = {"Off", "Low", "Mid", "High", "Max"};
    CHECK(choose_choice_style(five, 5) == ChoiceStyle::Segmented);
    CHECK(choose_choice_style(notes(), 18) == ChoiceStyle::Dropdown);
    CHECK(choose_choice_style({"Linear slope", "Logarithmic", "Exponential", "Program dependent", "Fixed", "Double"}, 6) ==
          ChoiceStyle::Dropdown);   // six, but long
    CHECK(choose_choice_style({}, 7) == ChoiceStyle::Dropdown);   // many steps, no labels
    CHECK(choose_choice_style({"Peak", "RMS", "Feedback"}, 3) == ChoiceStyle::Segmented);
    CHECK(clamp_panel_width(10) == kPanelMinWidth && clamp_panel_width(5000) == kPanelMaxWidth &&
          clamp_panel_width(500) == 500);
    MemoryPanelSettings s;
    CHECK(s.width() == kPanelDefaultWidth && !s.collapsed("a", "b"));
    s.set_collapsed("a", "b", true);
    CHECK(s.collapsed("a", "b") && !s.collapsed("a", "c") && !s.collapsed("x", "b"));
    return 0;
}

// Tests 1-3 for the panel as it is now.
int geometry(Scene& s, const std::string& label) {
    QQuickItem* const root = s.root;
    std::vector<QQuickItem*> cells, headers, sections;
    collect(root, k("param_"), cells);
    collect(root, k("sectionHeader_"), headers);
    collect(root, k("section_"), sections);
    CHECK_AT(!cells.empty(), label);
    QQuickItem* flick = named(root, k("insertPanelFlick"));
    CHECK_AT(flick != nullptr, label);

    std::vector<QRectF> blocks;   // what must not touch
    std::vector<std::string> names;
    for (QQuickItem* c : cells) {
        if (!c->isVisible()) continue;
        blocks.push_back(rect_in(root, c));
        names.push_back(c->objectName().toStdString());
    }
    for (QQuickItem* h : headers) {
        if (!h->isVisible() || h->height() <= 0) continue;
        blocks.push_back(rect_in(root, h));
        names.push_back(h->objectName().toStdString());
    }
    QQuickItem* tele = named(root, k("insertPanelTelemetry"));
    if (tele != nullptr && tele->isVisible() && tele->height() > 0) {
        blocks.push_back(rect_in(root, tele));
        names.push_back("telemetry");
    }
    // 1. No intersection.
    for (std::size_t i = 0; i < blocks.size(); ++i)
        for (std::size_t j = i + 1; j < blocks.size(); ++j) {
            const std::string what = label + ": " + names[i] + " and " + names[j];
            CHECK_AT(!overlap(blocks[i], blocks[j]), what);
        }
    for (QQuickItem* c : cells) {
        if (!c->isVisible()) continue;
        QQuickItem* sec = ancestor_named(c, k("section_"));
        CHECK_AT(sec != nullptr, label);
        const std::string what = label + ": " + c->objectName().toStdString() + " out of its section";
        CHECK_AT(inside(rect_in(root, c), rect_in(root, sec)), what);
    }

    for (QQuickItem* c : cells) {
        if (!c->isVisible()) continue;
        const std::string cell = label + ": " + c->objectName().toStdString();
        // 3. As tall as the content.
        CHECK_AT(c->height() + kEps >= c->childrenRect().height() + c->childrenRect().y(), cell);
        // 2. No clipping, nothing past the width.
        CHECK_AT(rect_in(root, c).right() <= rect_in(root, flick).right() + kEps, cell);
        std::vector<QQuickItem*> texts;
        collect(c, k(""), texts);
        for (QQuickItem* t : texts) {
            if (!t->isVisible()) continue;
            if (t->metaObject()->indexOfProperty("truncated") < 0) continue;
            const bool cut = t->property("truncated").toBool();
            const QString o = t->objectName();
            if (o.startsWith(k("name_"))) {
                if (!cut) continue;
                QQuickItem* tip = named(c, k("nametip_") + o.mid(5));
                CHECK_AT(tip != nullptr && !tip->property("text").toString().isEmpty() &&
                             tip->property("text").toString() == t->property("text").toString(),
                         cell + " name cut with no tooltip");
                continue;
            }
            CHECK_AT(!cut, cell + " text cut: " + t->property("text").toString().toStdString());
            if (o.startsWith(k("readout_")))
                CHECK_AT(t->property("contentWidth").toDouble() <= t->width() + kEps, cell + " readout wider than its cell");
        }
        // The segments and the drop-down stay in their cell.
        std::vector<QQuickItem*> parts;
        collect(c, k("choice"), parts);
        for (QQuickItem* p : parts)
            CHECK_AT(inside(rect_in(root, p), rect_in(root, c)), cell + " choice part " + p->objectName().toStdString());
    }
    CHECK_AT(flick->property("contentWidth").toDouble() <= flick->width() + kEps, label + ": scrolls sideways");
    return 0;
}

int every_catalog_every_width() {
    Scene s;
    CHECK(s.open());
    const std::vector<std::pair<int, const char*>> under_test = {{0, "delay"}, {1, "wide"}};
    for (const auto& slot : under_test)
        for (int width : {360, 456, 720}) {
            s.show_panel(slot.first, width);
            const std::string label = std::string(slot.second) + " at " + std::to_string(width);
            QQuickItem* panel = named(s.root, k("insertPanelResize"));
            CHECK_AT(panel != nullptr && std::lround(panel->parentItem()->width()) == width, label);
            if (geometry(s, label) != 0) return 1;
        }
    return 0;
}

int choices() {
    Scene s;
    CHECK(s.open());
    s.show_panel(0, kPanelDefaultWidth);
    // The delay's notes are a drop-down and no wrapped row of buttons.
    QQuickItem* box = named(s.root, k("choicebox_note_l"));
    CHECK(box != nullptr && named(s.root, k("choice_note_l_0")) == nullptr);
    QTest::mouseClick(&s.view, Qt::LeftButton, {}, centre(box));
    CHECK(box->property("open").toBool());
    QQuickItem* item = named(s.root, k("choiceitem_note_l_5"));
    CHECK(item != nullptr && item->isVisible());
    QTest::mouseClick(&s.view, Qt::LeftButton, {}, centre(item));
    s.r.settle();
    CHECK(!box->property("open").toBool());
    CHECK(std::fabs(s.r.fake.plugin_value(s.r.delay, "note_l") - 5.0f) < 1e-6f);
    // Keys step it too.
    QTest::mouseClick(&s.view, Qt::LeftButton, {}, centre(box));
    QTest::keyClick(&s.view, Qt::Key_Escape);
    QTest::keyClick(&s.view, Qt::Key_Down);
    s.r.settle();
    CHECK(std::fabs(s.r.fake.plugin_value(s.r.delay, "note_l") - 6.0f) < 1e-6f);
    // Three short labels are segments, six long ones a drop-down.
    s.show_panel(1, kPanelDefaultWidth);
    CHECK(named(s.root, k("choice_mode_0")) != nullptr && named(s.root, k("choicebox_mode")) == nullptr);
    CHECK(named(s.root, k("choicebox_curve")) != nullptr && named(s.root, k("choice_curve_0")) == nullptr);
    QTest::mouseClick(&s.view, Qt::LeftButton, {}, centre(named(s.root, k("choice_mode_2"))));
    s.r.settle();
    CHECK(std::fabs(s.r.fake.plugin_value(s.r.wide, "mode") - 2.0f) < 1e-6f);
    return 0;
}

int width_and_sections() {
    Scene s;
    CHECK(s.open());
    s.show_panel(1, kPanelDefaultWidth);
    CHECK(s.r.inserts.panelWidth() == kPanelDefaultWidth);
    s.r.inserts.setPanelWidth(5000);
    CHECK(s.r.inserts.panelWidth() == kPanelMaxWidth && s.r.settings.width() == kPanelMaxWidth);
    s.r.inserts.setPanelWidth(1);
    CHECK(s.r.inserts.panelWidth() == kPanelMinWidth && s.r.settings.width() == kPanelMinWidth);
    // The handle: dragging left widens the panel by as much.
    s.show_panel(1, kPanelDefaultWidth);
    QQuickItem* handle = named(s.root, k("insertPanelResize"));
    CHECK(handle != nullptr);
    const QPoint from = centre(handle);
    QTest::mousePress(&s.view, Qt::LeftButton, {}, from);
    QTest::mouseMove(&s.view, from - QPoint(20, 0));
    QTest::mouseMove(&s.view, from - QPoint(40, 0));
    QTest::mouseRelease(&s.view, Qt::LeftButton, {}, from - QPoint(40, 0));
    CHECK(s.r.inserts.panelWidth() == kPanelDefaultWidth + 40);
    CHECK(s.r.settings.width() == kPanelDefaultWidth + 40);

    // A section folds shut, hides its cells, and stays so when the panel reopens.
    QQuickItem* header = named(s.root, k("sectionHeader_Release"));
    QQuickItem* cell = named(s.root, k("param_rel"));
    CHECK(header != nullptr && cell != nullptr && cell->isVisible());
    QTest::mouseClick(&s.view, Qt::LeftButton, {}, centre(header));
    CHECK(!cell->isVisible() && s.r.settings.collapsed("urn:sonora:test:wide", "Release"));
    CHECK(named(s.root, k("param_thr"))->isVisible());   // the others are untouched
    s.r.inserts.closePanel();
    s.show_panel(1, kPanelDefaultWidth);
    CHECK(!named(s.root, k("param_rel"))->isVisible());
    QTest::mouseClick(&s.view, Qt::LeftButton, {}, centre(named(s.root, k("sectionHeader_Release"))));
    s.view.grabWindow();
    CHECK(named(s.root, k("param_rel"))->isVisible() && !s.r.settings.collapsed("urn:sonora:test:wide", "Release"));
    return 0;
}

// The header never overflows at the narrowest panel, Escape closes, a
// double-click on the handle restores the width, bypass dims the controls,
// an unnamed section has no heading to fold, and Remove asks twice.
int header_and_keys() {
    Scene s;
    CHECK(s.open());
    s.show_panel(1, kPanelMinWidth);
    QQuickItem* actions = named(s.root, k("insertPanelActions"));
    CHECK(actions != nullptr && actions->width() > 0);
    const QRectF bar = rect_in(s.root, actions);
    for (QQuickItem* c : actions->childItems())
        if (c->isVisible()) CHECK_AT(rect_in(s.root, c).right() <= bar.right() + kEps, c->objectName().toStdString());
    CHECK(named(s.root, k("insertPanelPresetSlot")) != nullptr);
    // No level meters declared: the column takes no room.
    QQuickItem* levels = named(s.root, k("pluginLevelMeters"));
    CHECK(levels != nullptr && !levels->isVisible());

    // Unnamed section: no heading, so nothing to fold.
    QQuickItem* last = named(s.root, k("sectionHeader_"));
    CHECK(last != nullptr && !last->isVisible());

    // Bypass dims the controls, they stay reachable.
    QQuickItem* params = named(s.root, k("insertPanelParams"));
    CHECK(params != nullptr && std::fabs(params->opacity() - 1.0) < 1e-6);
    s.r.inserts.toggleBypass(0, 1);
    QCoreApplication::processEvents();
    CHECK(std::fabs(params->opacity() - 0.6) < 1e-6 && params->isEnabled());
    s.r.inserts.toggleBypass(0, 1);

    // The handle: a double-click restores the default width.
    s.r.inserts.setPanelWidth(640);
    QCoreApplication::processEvents();
    s.view.grabWindow();
    QQuickItem* handle = named(s.root, k("insertPanelResize"));
    CHECK(handle != nullptr && s.r.inserts.panelWidth() == 640);
    QTest::mouseDClick(&s.view, Qt::LeftButton, {}, centre(handle));
    CHECK(s.r.inserts.panelWidth() == kPanelDefaultWidth);

    // Remove asks twice and is lit only after the first click.
    QQuickItem* remove = named(s.root, k("insertPanelRemove"));
    CHECK(remove != nullptr && !remove->property("active").toBool());
    QTest::mouseClick(&s.view, Qt::LeftButton, {}, centre(remove));
    CHECK(remove->property("active").toBool() && s.r.inserts.controller().slot(0, 1).present);
    QTest::mouseClick(&s.view, Qt::LeftButton, {}, centre(remove));
    s.r.settle();
    CHECK(!s.r.inserts.controller().slot(0, 1).present);

    // Escape closes the panel.
    s.show_panel(0, kPanelDefaultWidth);
    CHECK(s.r.inserts.panelOpen());
    CHECK(QTest::qWaitForWindowActive(&s.view));
    QTest::keyClick(&s.view, Qt::Key_Escape);
    CHECK(!s.r.inserts.panelOpen());
    return 0;
}

// The panel lifted off the right edge: it moves by its title, is sized by its
// corner, leaves the mixer clickable, and docks back where it was.
int floating_panel() {
    Scene s;
    CHECK(s.open());
    s.show_panel(1, kPanelDefaultWidth);
    QQuickItem* panel = named(s.root, k("insertPanelResize"))->parentItem();
    QQuickItem* button = named(s.root, k("insertPanelFloat"));
    CHECK(panel != nullptr && button != nullptr);
    const QRectF window = rect_in(s.root, s.root);
    const QRectF docked = rect_in(s.root, panel);
    const auto settle = [&] {
        QCoreApplication::processEvents();
        s.view.grabWindow();
    };

    QTest::mouseClick(&s.view, Qt::LeftButton, {}, centre(button));
    settle();
    const QRectF lifted = rect_in(s.root, panel);
    CHECK(inside(lifted, window) && std::fabs(lifted.left() - docked.left()) > 1.0 && !named(s.root, k("insertPanelResize"))->isVisible());
    CHECK(named(s.root, k("insertPanelCorner"))->isVisible() && button->property("text").toString() == k("Dock"));

    // The title moves it, and it stays inside the window.
    QQuickItem* title = named(s.root, k("insertPanelDrag"));
    const QPoint from = centre(title);
    QTest::mousePress(&s.view, Qt::LeftButton, {}, from);
    QTest::mouseMove(&s.view, from + QPoint(-40, 10));
    QTest::mouseMove(&s.view, from + QPoint(-100, 30));
    QTest::mouseRelease(&s.view, Qt::LeftButton, {}, from + QPoint(-100, 30));
    settle();
    const QRectF moved = rect_in(s.root, panel);
    CHECK(std::fabs(moved.left() - (lifted.left() - 100)) < 1.5 && std::fabs(moved.top() - (lifted.top() + 30)) < 1.5);
    QTest::mousePress(&s.view, Qt::LeftButton, {}, centre(title));
    QTest::mouseMove(&s.view, centre(title) + QPoint(-5000, -5000));
    QTest::mouseRelease(&s.view, Qt::LeftButton, {}, centre(title) + QPoint(-5000, -5000));
    settle();
    CHECK(inside(rect_in(s.root, panel), window));

    // The corner sizes it, never under the minimum.
    const QRectF before = rect_in(s.root, panel);
    QQuickItem* corner = named(s.root, k("insertPanelCorner"));
    const QPoint grip = centre(corner);
    QTest::mousePress(&s.view, Qt::LeftButton, {}, grip);
    QTest::mouseMove(&s.view, grip + QPoint(-30, -20));
    QTest::mouseMove(&s.view, grip + QPoint(-60, -40));
    QTest::mouseRelease(&s.view, Qt::LeftButton, {}, grip + QPoint(-60, -40));
    settle();
    const QRectF sized = rect_in(s.root, panel);
    CHECK(std::fabs(sized.width() - (before.width() - 60)) < 1.5 && std::fabs(sized.height() - (before.height() - 40)) < 1.5);
    CHECK(sized.left() == before.left() || std::fabs(sized.left() - before.left()) < 1.5);

    // A click on the mixer beside it does not close it.
    CHECK(s.r.inserts.panelOpen());
    QTest::mouseClick(&s.view, Qt::LeftButton, {}, QPoint(30, static_cast<int>(rect_in(s.root, panel).center().y())));
    settle();
    CHECK(s.r.inserts.panelOpen());

    // Dock: back on the right edge, as it was.
    QTest::mouseClick(&s.view, Qt::LeftButton, {}, centre(button));
    settle();
    const QRectF back = rect_in(s.root, panel);
    CHECK(std::fabs(back.left() - docked.left()) < 1.5 && std::fabs(back.width() - docked.width()) < 1.5);
    CHECK(named(s.root, k("insertPanelResize"))->isVisible() && !named(s.root, k("insertPanelCorner"))->isVisible());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (pure_style() != 0) return 1;
    if (every_catalog_every_width() != 0) return 1;
    if (choices() != 0) return 1;
    if (width_and_sections() != 0) return 1;
    if (header_and_keys() != 0) return 1;
    if (floating_panel() != 0) return 1;
    std::puts("PASS ui_insert_panel_layout");
    return 0;
}
