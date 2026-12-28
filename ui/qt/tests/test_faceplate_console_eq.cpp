// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Console EQ's editor (FaceplateConsoleEq.qml): which plug-in gets it, that
// every control on it moves its own parameter, that it fits the smallest
// window with no scroll, and that no text runs into anything, with the
// response window shown and hidden and at every end of the selectors; and the
// strip's compact view.
#include <QGuiApplication>
#include <cstdio>
#include <string>

#include "clarity_rig.h"
#include "faceplate_text.h"
#include "faceplate_words.h"
#include "plugin_faceplate.h"
#include "scenes/faceplate_catalog.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::test;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

double position(ClarityRig& r, const char* key) {
    return r.inserts.panelValues().value(k(key)).toMap().value(k("position")).toDouble();
}
int step(ClarityRig& r, const char* key) {
    return r.inserts.panelValues().value(k(key)).toMap().value(k("step")).toInt();
}
void click(ClarityRig& r, QQuickItem* item) {
    QTest::mouseClick(&r.view, Qt::LeftButton, {}, centre(item));
    r.settle();
}
void drag_up(ClarityRig& r, QQuickItem* item, int by) {
    const QPoint from = centre(item);
    QTest::mousePress(&r.view, Qt::LeftButton, {}, from);
    QTest::mouseMove(&r.view, from - QPoint(0, by / 2));
    QTest::mouseMove(&r.view, from - QPoint(0, by));
    QTest::mouseRelease(&r.view, Qt::LeftButton, {}, from - QPoint(0, by));
    r.settle();
}

int chosen() {
    const Faceplate* f = faceplate_for(facecat::console_eq());
    CHECK(f != nullptr && f->kind == "consoleeq" && f->product == "AS Console EQ");
    api::PluginInfo cut = facecat::console_eq();
    cut.params.pop_back();
    CHECK(faceplate_for(cut) == nullptr);
    return 0;
}

int controls() {
    ClarityRig r(2, {facecat::console_eq()});
    CHECK(r.open("mix", 1280, 720));
    r.show_panel(0);
    QQuickItem* plate = named(r.root, k("faceplate_consoleeq"));
    QQuickItem* host = named(r.root, k("faceplateView"));
    QQuickItem* flick = named(r.root, k("insertPanelFlick"));
    CHECK(plate != nullptr && host != nullptr && flick != nullptr);
    // Fits the smallest window: the whole unit is visible without scrolling.
    CHECK(host->height() <= flick->height() + 0.5);

    // Every knob moves its parameter.
    for (const char* key : {"drive", "output", "high_q", "mid_q", "low_q", "hpf_q", "high_gain", "mid_gain",
                            "low_gain"}) {
        QQuickItem* knob = named(plate, k("faceKnob_") + k(key));
        CHECK(knob != nullptr && knob->isVisible());
        const double before = position(r, key);
        // The Q knobs are printed reversed: up lowers the value.
        const bool reversed = std::string(key).find("_q") != std::string::npos;
        drag_up(r, knob, 30);
        CHECK(reversed ? position(r, key) < before : position(r, key) > before);
    }
    // Each printed position of a ring is a button.
    const std::pair<const char*, int> rings[] = {{"high_freq", 3}, {"mid_freq", 6}, {"low_freq", 4}};
    for (const auto& [key, last] : rings) {
        for (int i = last; i >= 0; --i) {
            QQuickItem* mark = named(plate, k("faceMarkArea_") + k(key) + k("_") + QString::number(i));
            CHECK(mark != nullptr);
            click(r, mark);
            CHECK(step(r, key) == i);
        }
    }
    // The high pass is a stepped knob.
    const double hp = position(r, "hpf_freq");
    drag_up(r, named(plate, k("faceKnob_hpf_freq")), 80);
    CHECK(position(r, "hpf_freq") > hp);
    for (const char* key : {"high_bell", "low_bell", "eq_in", "phase"}) {
        QQuickItem* button = named(plate, k("faceButtonArea_") + k(key));
        CHECK(button != nullptr);
        const int before = step(r, key);
        click(r, button);
        CHECK(step(r, key) == 1 - before);
    }
    // IN is the insert's bypass.
    QQuickItem* in = named(plate, k("faceButtonArea_in"));
    CHECK(in != nullptr);
    click(r, in);
    CHECK(r.inserts.panelSlotInfo().value(k("bypass")).toBool());
    click(r, in);
    CHECK(!r.inserts.panelSlotInfo().value(k("bypass")).toBool());
    return 0;
}

int layout() {
    ClarityRig r(2, {facecat::console_eq()});
    CHECK(r.open("mix", 1280, 720));
    r.show_panel(0);
    QQuickItem* plate = named(r.root, k("faceplate_consoleeq"));
    QQuickItem* host = named(r.root, k("faceplateView"));
    CHECK(plate != nullptr && host != nullptr);
    const auto scale = [&] { return host->property("drawScale").toDouble(); };
    const auto put = [&](const char* key, double pos) {
        r.inserts.paramBegin();
        r.inserts.paramPosition(k(key), pos);
        r.inserts.paramEnd();
    };
    for (double end : {0.0, 1.0}) {
        for (const char* key : {"drive", "high_freq", "high_gain", "high_q", "mid_freq", "mid_q", "low_freq", "low_q",
                                "hpf_freq", "hpf_q", "output"})
            put(key, end);
        r.settle();
        r.polish();
        CHECK(text_is_clear(r.root, plate, scale()));
    }
    // With the response window hidden the module stands alone.
    click(r, named(plate, k("faceButtonArea_curve")));
    r.polish();
    CHECK(plate->width() == 330.0);
    CHECK(text_is_clear(r.root, plate, scale()));
    return 0;
}

// The strip's compact view (design section 7): the curve and four settings,
// no section chips; the slot keeps the name alone, without dots.
int strip() {
    ClarityRig r(2, {facecat::console_eq()});
    CHECK(r.open("mix", 1280, 900));
    QQuickItem* slot = named(r.root, k("insert_0_0"));
    CHECK(slot != nullptr && named(slot, k("slotDot_0")) == nullptr);
    r.mixer.setShowChannelView(true);
    r.polish();
    QQuickItem* unit = named(r.root, k("stripUnit0"));
    CHECK(unit != nullptr && unit->isVisible());
    CHECK(named(unit, k("stripUnitChip_0_EQ")) == nullptr);
    CHECK(overlapping_words(r.root, unit, "Console EQ compact view") == 0);
    QTest::mouseClick(&r.view, Qt::LeftButton, {}, centre(unit));
    r.settle();
    CHECK(r.inserts.panelOpen());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    sonora::ui::register_types();
    if (chosen() || controls() || layout() || strip()) return 1;
    std::puts("faceplate_console_eq: ok");
    return 0;
}
