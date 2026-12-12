// SPDX-License-Identifier: GPL-3.0-or-later
//
// The compact toolbar (ADR-0250) in the real QML on the offscreen platform and
// a fake engine: one 36 px bar over both windows, every kept objectName, each
// icon sending its command, the active mode and tool lit, the tooltip showing
// the active profile's key, the Grid dropdown, the fold to a 14 px strip that
// keeps the alarms, and the 1280 px fit. Nothing waits on a wall clock: the
// tooltip is read through the forced `hot` property.
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QSignalSpy>
#include <QTest>
#include <algorithm>
#include <cstdio>
#include <vector>
#include <string>

#include "icon_item.h"
#include "key_router.h"
#include "peak_source.h"
#include "qt_keys.h"
#include "recording_adapter.h"
#include "register_types.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
#include "sonora/keymap.h"
#include "test_font_helper.h"
#include "theme.h"
#include "timeline_document.h"
#include "transport_model.h"

using namespace sonora;
using namespace sonora::ui;

namespace {

int failures = 0;

#define OK(cond)                                                                    \
    do {                                                                            \
        if (!(cond)) {                                                              \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
            ++failures;                                                             \
        }                                                                           \
    } while (0)

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems()) {
        if (QQuickItem* f = named(c, name)) return f;
    }
    return nullptr;
}

void click(QQuickView& view, QQuickItem* item) {
    view.grabWindow();
    const QPointF c = item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
    QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, c.toPoint());
}

struct Rig {
    test::RecordingAdapter engine{4, api::testing::FakeEngine::engine_commands()};
    KeyMap map;
    model::Snapshot demo = make_demo_session(4, 48000);
    ModelDocument document{std::move(demo)};
    SyntheticPeakSource peaks{48000, 120.0};
    SessionModel session{document, peaks, true};
    KeyRouter router;
    TransportModel transport{
        [this]() -> const model::SessionSettings& { return session.controller().snapshot().settings; },
        [this]() { return session.controller().selection().insertion; }};
    ShellModel model;
    QQuickView view;
    QQuickItem* root = nullptr;

    static KeyMap load(const char* file) {
        KeyMap m;
        std::string err;
        OK(KeyMap::load_file(std::string(SONORA_KEYMAP_DIR) + "/" + file, m, err));
        return m;
    }

    explicit Rig(int width, const char* profile = "protools.json", bool frameless = false)
        : map(load(profile)),
          router(map, engine.info().implemented_commands,
                 [this](const std::string& c, const CommandContext& ctx) {
                     return engine.send(c, ctx);
                 }),
          model(engine, router) {
        session.installCommands(router.local());
        transport.installCommands(router.local());
        router.prepare(qt_device_chords(true));
        link_transport(model, session, transport);
        if (frameless) view.setFlags(view.flags() | Qt::FramelessWindowHint);
        view.resize(width, 720);
        view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&model)},
                                   {QStringLiteral("session"), QVariant::fromValue(&session)}});
        view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
        for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
        OK(view.status() == QQuickView::Ready);
        if (view.status() != QQuickView::Ready) return;
        root = view.rootObject();
        root->setProperty("transport", QVariant::fromValue(&transport));
        view.show();
        model.tick();
    }
    QQuickItem* item(const char* name) const {
        return root ? named(root, QString::fromLatin1(name)) : nullptr;
    }
    void tick4() {
        for (int i = 0; i < 4; ++i) model.tick();
    }
};

void test_height_and_names() {
    Rig r(1280);
    if (r.root == nullptr) return;
    QQuickItem* bar = r.item("toolbar");
    OK(bar != nullptr && bar->height() == theme::kBarHeight && theme::kBarHeight == 36);
    for (const char* n : {"transportButton", "fileMenuButton", "openButton", "editMenuButton",
                          "trackMenuButton", "setupMenuButton", "barRecord", "barLoop",
                          "barLoopRecord", "barPunch", "mainCounter", "mainCounterCaption",
                          "recordRefusal", "recordRefusalText", "fadeShape", "crossfadeShape",
                          "banner", "bannerText", "sessionName"}) {
        OK(r.item(n) != nullptr);
        if (r.item(n) == nullptr) std::fprintf(stderr, "missing objectName %s\n", n);
    }
    // Both windows start below the one bar: the condition is a chip in it now,
    // not a bar of its own.
    QQuickItem* edit = r.item("editWindow");
    QQuickItem* banner = r.item("banner");
    OK(edit != nullptr && banner != nullptr);
    if (edit != nullptr && banner != nullptr) {
        OK(qFuzzyCompare(edit->mapToScene(QPointF(0, 0)).y() + 1.0,
                         bar->height() + 1.0));
    }
}

void test_icons_send_commands_and_light() {
    Rig r(1280);
    if (r.root == nullptr) return;
    // The transport buttons go to the engine; modes and tools are the
    // session's own commands, checked below by what they light.
    for (const char* cmd : {"transport.return_to_zero", "transport.stop", "transport.toggle_play"}) {
        QQuickItem* b = r.item((std::string("btn:") + cmd).c_str());
        OK(b != nullptr);
        if (b == nullptr) continue;
        r.engine.sent.clear();
        click(r.view, b);
        OK(!r.engine.sent.empty() && r.engine.sent.back().command == cmd);
    }
    // The mode and tool that were pressed are the lit ones.
    click(r.view, r.item("btn:edit.mode.shuffle"));
    OK(r.session.editMode() == QStringLiteral("Shuffle"));
    OK(r.item("btn:edit.mode.shuffle")->property("active").toBool());
    OK(!r.item("btn:edit.mode.spot")->property("active").toBool());
    click(r.view, r.item("btn:tool.trim"));
    OK(r.session.tool() == QStringLiteral("Trim"));
    OK(r.item("btn:tool.trim")->property("active").toBool());
    OK(!r.item("btn:tool.smart")->property("active").toBool());
}

void test_tooltip_keys_follow_the_profile() {
    for (const char* profile : {"protools.json", "logic.json"}) {
        Rig r(1280, profile);
        if (r.root == nullptr) return;
        QQuickItem* smart = r.item("btn:tool.smart");
        QQuickItem* stop = r.item("btn:transport.stop");
        OK(smart != nullptr && stop != nullptr);
        if (smart == nullptr || stop == nullptr) return;
        const QString key = r.model.keyFor(QStringLiteral("tool.smart"));
        smart->setProperty("hot", true);
        const QString tip = smart->property("tipText").toString();
        if (key.isEmpty()) {
            OK(tip == QStringLiteral("Smart tool"));
        } else {
            OK(tip.startsWith(QStringLiteral("Smart tool (")) && tip.endsWith(QLatin1Char(')')));
            OK(tip.contains(key.section(QLatin1Char('+'), -1), Qt::CaseInsensitive));
        }
        // Stop shares its key with Play, so it shows none.
        OK(stop->property("tipText").toString() == QStringLiteral("Stop"));
        // The tooltip bubble follows `hot`, with no wall-clock wait.
        QQuickItem* bubble = nullptr;
        for (QQuickItem* c : smart->childItems()) {
            if (c->property("shown").isValid()) bubble = c;
        }
        OK(bubble != nullptr && bubble->isVisible());
    }
    Rig pt(1280, "protools.json");
    if (pt.root != nullptr) {
        OK(pt.item("btn:tool.smart")->property("tipText").toString() ==
           QStringLiteral("Smart tool (Ctrl+7)"));
    }
}

void test_grid_dropdown_picks() {
    Rig r(1280);
    if (r.root == nullptr) return;
    QQuickItem* dd = r.item("gridDropdown");
    OK(dd != nullptr);
    if (dd == nullptr) return;
    QQuickItem* field = named(dd, QStringLiteral("dropdownField"));
    click(r.view, field);
    OK(dd->property("open").toBool());
    QQuickItem* row = nullptr;
    QList<QQuickItem*> stack{named(dd, QStringLiteral("dropdownList"))};
    while (!stack.isEmpty()) {
        QQuickItem* i = stack.takeLast();
        for (QQuickItem* c : i->childItems()) {
            stack << c;
            if (c->objectName() == QStringLiteral("dropdownRow") &&
                c->childItems().size() > 0 &&
                c->childItems().first()->property("text").toString() == QStringLiteral("1/8")) {
                row = c;
            }
        }
    }
    OK(row != nullptr);
    if (row == nullptr) return;
    click(r.view, row);
    OK(r.session.gridValue() == QStringLiteral("1/8"));
    OK(!dd->property("open").toBool());
}

void test_collapse_keeps_the_alarms() {
    Rig r(1280);
    if (r.root == nullptr) return;
    QQuickItem* bar = r.item("toolbar");
    OK(r.item("xrunBadge") != nullptr && !r.item("xrunBadge")->isVisible());   // hidden at zero
    r.engine.snapshot.xruns = 3;
    r.tick4();
    // The count shows in the bar itself, not only inside the overflow menu.
    QQuickItem* badge = r.item("xrunBadge");
    OK(badge != nullptr && badge->isVisible());
    OK(named(badge, QStringLiteral("xrunCount"))->property("text").toInt() == 3);
    OK(!r.item("overflowMenu")->isVisible());
    click(r.view, r.item("collapseButton"));
    OK(bar->height() == theme::kBarCollapsedHeight && theme::kBarCollapsedHeight == 14);
    QQuickItem* strip = r.item("collapsedStrip");
    OK(strip != nullptr && strip->isVisible());
    OK(r.item("recordDot")->isVisible() && r.item("collapsedCounter")->isVisible());
    OK(r.item("xrunBadgeStrip")->isVisible());
    OK(!r.item("barLeft")->isVisible());
    click(r.view, r.item("expandButton"));
    OK(bar->height() == theme::kBarHeight);
}

void test_fits_1280(bool frameless) {
    Rig r(1280, "protools.json", frameless);
    if (r.root == nullptr) return;
    // Every group is shown in turn: the rarely seen chips too.
    QQuickItem* left = r.item("barLeft");
    QQuickItem* right = r.item("barRight");
    QQuickItem* bar = r.item("toolbar");
    OK(left != nullptr && right != nullptr && bar != nullptr);
    if (left == nullptr || right == nullptr) return;
    r.engine.snapshot.xruns = 12;
    r.tick4();
    r.view.grabWindow();   // polish: the rows lay out lazily
    OK(bar->width() == 1280);
    const qreal left_end = left->mapToItem(bar, QPointF(left->width(), 0)).x();
    const qreal right_start = right->mapToItem(bar, QPointF(0, 0)).x();
    std::fprintf(stderr, "1280 frameless=%d: left ends %.0f, right starts %.0f\n", frameless, left_end, right_start);
    OK(left_end <= right_start);
    OK(right_start + right->width() <= bar->width());
    // The two record-mode chips on as well: still no overlap.
    model::SessionSettings st = r.session.controller().snapshot().settings;
    st.transport.quick_punch = true;
    st.transport.input_only = true;
    std::string why;
    OK(r.document.submit(model::SetSettings{st}, why));
    r.session.documentUpdated();
    r.tick4();
    OK(r.item("barQuickPunch")->isVisible() && r.item("barInputOnly")->isVisible());
    r.view.grabWindow();
    const qreal right_start2 = right->mapToItem(bar, QPointF(0, 0)).x();
    const qreal left_end2 = left->mapToItem(bar, QPointF(left->width(), 0)).x();
    std::fprintf(stderr, "1280 frameless=%d with chips: left ends %.0f, right starts %.0f\n", frameless, left_end2, right_start2);
    OK(left_end2 <= right_start2);
}

// The window controls show only on a frameless window: never on the kiosk's.
void test_window_controls() {
    Rig framed(1280);
    if (framed.root == nullptr) return;
    OK(framed.item("windowClose") != nullptr && !framed.item("windowClose")->isVisible());
    Rig bare(1280, "protools.json", true);
    if (bare.root == nullptr) return;
    for (const char* n : {"windowMinimize", "windowMaximize", "windowClose"}) {
        OK(bare.item(n) != nullptr && bare.item(n)->isVisible());
    }
    // Maximize is a toggle: its name follows the window's state.
    OK(bare.item("windowMaximize")->property("name").toString() == QStringLiteral("Maximize"));
}

// The icons are not black: the colour is written into the SVG, so a real GPU
// draws the Theme colour (a shader tint cannot lift black).
void test_icons_are_coloured() {
    const QColor red(0xff, 0x40, 0x40);
    const QImage img = render_icon(QStringLiteral("play"), red, 48);
    OK(!img.isNull());
    int hits = 0;
    for (int y = 0; y < img.height(); ++y) {
        for (int x = 0; x < img.width(); ++x) {
            const QColor c = img.pixelColor(x, y);
            if (c.alpha() > 240 && qAbs(c.red() - red.red()) < 4 && qAbs(c.green() - red.green()) < 4) ++hits;
        }
    }
    OK(hits > 100);
    OK(render_icon(QStringLiteral("no-such-icon"), red, 48).isNull());

    // On screen: the idle Trim tool icon is Theme.textSecondary, not black.
    Rig r(1280);
    if (r.root == nullptr) return;
    QQuickItem* b = r.item("btn:tool.trim");
    QQuickItem* icon = b != nullptr ? named(b, QStringLiteral("icon")) : nullptr;
    OK(icon != nullptr);
    const QImage shot = r.view.grabWindow();
    OK(icon != nullptr && icon->property("loaded").toBool());
    if (icon == nullptr) return;
    const QColor want = QColor::fromRgba(theme::kTextSecondary);
    const QRect box = icon->mapRectToScene(QRectF(0, 0, icon->width(), icon->height())).toAlignedRect();
    // Strokes are 1.5 px, so few pixels are full coverage: the strongest
    // pixel must reach the theme colour, and none may be black.
    QColor best(0, 0, 0);
    int dark = 0;
    for (int y = box.top(); y <= box.bottom(); ++y) {
        for (int x = box.left(); x <= box.right(); ++x) {
            const QColor c = shot.pixelColor(x, y);
            if (c.red() + c.green() + c.blue() > best.red() + best.green() + best.blue()) best = c;
            if (c.red() < 20 && c.green() < 20 && c.blue() < 20) ++dark;
        }
    }
    std::fprintf(stderr, "icon strongest pixel %s, want %s\n", qPrintable(best.name()), qPrintable(want.name()));
    OK(qAbs(best.red() - want.red()) < 24 && qAbs(best.green() - want.green()) < 24 &&
       qAbs(best.blue() - want.blue()) < 24);
    // The panel is dark but never pure black; black pixels would be the icon's.
    OK(dark == 0);
}

// ADR-0376: the Trim and Grab buttons carry a sub-mode list. A plain click only
// picks the tool; a right-click opens the list of three, picking one sends its
// command, and the button shows the mode's mark and names it in the tooltip.
void click_right(QQuickView& view, QQuickItem* item) {
    view.grabWindow();
    const QPointF c = item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
    QTest::mouseClick(&view, Qt::RightButton, Qt::NoModifier, c.toPoint());
}

int rows_of(QQuickItem* list) {
    int n = 0;
    std::vector<QQuickItem*> todo{list};
    while (!todo.empty()) {
        QQuickItem* i = todo.back();
        todo.pop_back();
        if (i->objectName() == QStringLiteral("modeRow")) ++n;
        for (QQuickItem* c : i->childItems()) todo.push_back(c);
    }
    return n;
}

QQuickItem* row_of(QQuickItem* list, int index) {
    std::vector<QQuickItem*> found;
    std::vector<QQuickItem*> todo{list};
    while (!todo.empty()) {
        QQuickItem* i = todo.back();
        todo.pop_back();
        if (i->objectName() == QStringLiteral("modeRow")) found.push_back(i);
        for (QQuickItem* c : i->childItems()) todo.push_back(c);
    }
    std::sort(found.begin(), found.end(), [](QQuickItem* a, QQuickItem* b) { return a->y() < b->y(); });
    return index < static_cast<int>(found.size()) ? found[static_cast<std::size_t>(index)] : nullptr;
}

// A press and hold opens a tool's list; on every other button it stays a click.
// The hold is waited on as its signal, with the interval cut to a millisecond.
void test_hold_still_clicks() {
    Rig r(1280);
    if (r.root == nullptr) return;
    QQuickItem* stop = r.item("btn:transport.stop");
    OK(stop != nullptr);
    if (stop == nullptr) return;
    QQuickItem* area = named(stop, QStringLiteral("buttonArea"));
    OK(area != nullptr && area->setProperty("pressAndHoldInterval", 1));
    if (area == nullptr) return;
    QSignalSpy held(area, SIGNAL(pressAndHold(QQuickMouseEvent*)));
    OK(held.isValid());
    r.view.grabWindow();
    const QPoint c = stop->mapToScene(QPointF(stop->width() / 2, stop->height() / 2)).toPoint();
    r.engine.sent.clear();
    QTest::mousePress(&r.view, Qt::LeftButton, Qt::NoModifier, c);
    OK(!held.isEmpty() || held.wait());
    // The offscreen window can drop the hover while the loop runs; a hand
    // that holds a button is still over it, so say so before letting go.
    const QPoint still = c + QPoint(1, 0);
    QTest::mouseMove(&r.view, still);
    QTest::mouseRelease(&r.view, Qt::LeftButton, Qt::NoModifier, still);
    OK(!r.engine.sent.empty() && r.engine.sent.back().command == "transport.stop");
}

void test_tool_submode_popup() {
    Rig r(1280);
    if (r.root == nullptr) return;
    struct Case {
        const char* command;
        const char* tool;
        const char* second;   // the row picked, by index 1
        const char* mark;
        bool trim;
    };
    for (const Case& c : {Case{"btn:tool.trim", "Trim", "Stretch", "Str", true},
                          Case{"btn:tool.grab", "Grab", "Separate", "Sep", false}}) {
        QQuickItem* button = r.item(c.command);
        OK(button != nullptr);
        if (button == nullptr) continue;
        QQuickItem* list = named(button, QStringLiteral("modeList"));
        OK(list != nullptr && !list->isVisible());
        if (list == nullptr) continue;
        click(r.view, button);
        OK(r.session.tool() == QString::fromLatin1(c.tool) && !list->isVisible());
        click_right(r.view, button);
        OK(list->isVisible() && rows_of(list) == 3);
        // The first mode has no mark; the button reads as a plain tool.
        OK(button->property("mark").toString().isEmpty());
        QQuickItem* row = row_of(list, 1);
        OK(row != nullptr);
        if (row == nullptr) continue;
        r.view.grabWindow();
        const QPointF p = row->mapToScene(QPointF(row->width() / 2, row->height() / 2));
        QTest::mouseClick(&r.view, Qt::LeftButton, Qt::NoModifier, p.toPoint());
        OK(!list->isVisible());
        OK((c.trim ? r.session.trimMode() : r.session.grabMode()) == QString::fromLatin1(c.second));
        OK(button->property("choice").toString() == QString::fromLatin1(c.second));
        OK(button->property("mark").toString() == QString::fromLatin1(c.mark));
        QQuickItem* mark = named(button, QStringLiteral("modeMark"));
        OK(mark != nullptr && mark->isVisible());
        OK(button->property("tipText").toString().contains(QString::fromLatin1(c.second)));
    }
}

}  // namespace

// The edit modes are words, the counter is one width at every window width,
// and the right cluster never reaches the left one (Nudge against Take 1).
void test_modes_counter_and_right_cluster() {
    for (int w : {1280, 1400, 1440, 1500, 1600, 1920}) for (bool frameless : {false, true}) {
        Rig r(w, "protools.json", frameless);
        if (r.root == nullptr) return;
        // The rarely seen chips on: the worst case for the room.
        model::SessionSettings st = r.session.controller().snapshot().settings;
        st.transport.quick_punch = true;
        st.transport.input_only = true;
        std::string why;
        OK(r.document.submit(model::SetSettings{st}, why));
        r.session.documentUpdated();
        r.tick4();
        r.view.grabWindow();
        QQuickItem* bar = r.item("toolbar");
        QQuickItem* left = r.item("barLeft");
        QQuickItem* right = r.item("barRight");
        QQuickItem* nudge = r.item("nudgeDropdown");
        OK(bar != nullptr && left != nullptr && right != nullptr && nudge != nullptr);
        if (bar == nullptr || left == nullptr || right == nullptr || nudge == nullptr) return;
        for (const char* cmd : {"shuffle", "slip", "spot", "grid"}) {
            QQuickItem* m = r.item((std::string("btn:edit.mode.") + cmd).c_str());
            OK(m != nullptr);
            if (m == nullptr) continue;
            QQuickItem* label = named(m, QStringLiteral("label"));
            OK(label != nullptr && label->isVisible() && !label->property("text").toString().isEmpty());
            OK(label != nullptr && label->width() <= m->width());
        }
        QQuickItem* counter = r.item("mainCounter");
        OK(counter != nullptr);
        // Every format, with the widest position it can show: the caption
        // has its own line, the value fits the box unshrunk, and nothing
        // leaves the box or the 32 px (the box is sized from the font).
        const char* widest[] = {"999|16|999", "9:59:59.999", "00:00:00:00", "999999999999"};
        for (int pass = 0; pass < 4 && counter != nullptr; ++pass) {
            if (pass > 0) { r.session.cycleMainCounter(); r.tick4(); }
            counter->setProperty("text", QString::fromLatin1(widest[pass]));
            r.view.grabWindow();
            QQuickItem* cap = r.item("mainCounterCaption");
            QQuickItem* box = counter->parentItem();
            const QRectF c = cap->mapRectToItem(box, QRectF(0, 0, cap->width(), cap->height()));
            const QRectF v = counter->mapRectToItem(box, QRectF(0, 0, counter->width(), counter->height()));
            OK(c.bottom() <= v.top());
            OK(c.top() >= 0 && v.bottom() <= box->height());
            OK(box->height() <= theme::kBarHeight);
            OK(counter->property("naturalWidth").toReal() <= counter->width());
            OK(cap->property("contentWidth").toReal() <= cap->width());
            OK(cap->property("contentHeight").toReal() <= cap->height());
            QQuickItem* shown = r.item("counterValueText");
            OK(shown != nullptr && shown->property("contentWidth").toReal() <= shown->width());
            OK(shown != nullptr && shown->property("contentHeight").toReal() <= shown->height());
            if (pass == 3) {
                OK(box->width() >= counter->property("naturalWidth").toReal() + 12);
                const qreal box_end = box->mapToItem(bar, QPointF(box->width(), 0)).x();
                std::fprintf(stderr, "%d: counter box %.0f wide, ends %.0f\n", w, box->width(), box_end);
            }
        }
        const qreal nudge_end = nudge->mapToItem(bar, QPointF(nudge->width(), 0)).x();
        const qreal right_start = right->mapToItem(bar, QPointF(0, 0)).x();
        std::fprintf(stderr, "%d: nudge ends %.0f, right starts %.0f\n", w, nudge_end, right_start);
        OK(nudge_end <= right_start);
        if (QQuickItem* take = r.item("takeText"); take != nullptr && take->isVisible()) {
            OK(take->width() >= 56);
        }
    }
}

// One 22 px status line; the key hints are on demand, not a strip.
void test_one_status_line() {
    Rig r(1280);
    if (r.root == nullptr) return;
    r.view.grabWindow();
    QQuickItem* footer = r.item("statusLine");
    OK(footer != nullptr);
    if (footer == nullptr) return;
    QQuickItem* column = footer->parentItem();
    OK(column->parentItem()->height() == 22);
    QQuickItem* hint = r.item("keysHint");
    OK(hint != nullptr && !hint->isVisible());
    OK(r.item("keysButton")->isVisible());
}

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    // A larger system font, for the variant that must not spill either.
    if (qEnvironmentVariableIsSet("SONORA_TEST_BIG_FONT")) {
        QFont f = app.font();
        f.setPointSize(f.pointSize() + 6);
        app.setFont(f);
    }
    if (!sonora_test::registerTestFont()) return 1;
    register_types();
    test_height_and_names();
    test_icons_send_commands_and_light();
    test_tooltip_keys_follow_the_profile();
    test_grid_dropdown_picks();
    test_collapse_keeps_the_alarms();
    test_fits_1280(false);
    test_fits_1280(true);
    test_window_controls();
    // Samples pixels at a fixed size: meaningful at scale 1 only.
    if (!qEnvironmentVariableIsSet("QT_SCALE_FACTOR") && !qEnvironmentVariableIsSet("SONORA_TEST_BIG_FONT")) test_icons_are_coloured();
    test_modes_counter_and_right_cluster();
    test_one_status_line();
    test_tool_submode_popup();
    test_hold_still_clicks();
    if (failures != 0) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
