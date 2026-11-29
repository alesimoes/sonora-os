// SPDX-License-Identifier: GPL-3.0-or-later
//
// The hardware-style faceplates of the insert panel (plugin_faceplate.h,
// FaceplateView.qml):
//   - which catalog entry gets which faceplate, and that an entry missing a
//     parameter the panel carries, or any other plug-in, gets none;
//   - the panel leads with the faceplate, widens for it, and lists under it
//     only the parameters it does not carry; "Controls" brings the generic
//     sections back, and a plug-in with no faceplate never sees the switch;
//   - each kind of control moves its parameter through the model: a knob by
//     a drag (and one printed against its parameter the other way), a bat
//     toggle, the ratio buttons with Shift for "all buttons", a selector by
//     its printed position and by its handle, the POWER switch as bypass;
//   - the meter says NO DATA until a frame arrives, then reads it.
#include <QGuiApplication>
#include <cmath>
#include <cstdio>

#include "clarity_rig.h"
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

api::PluginInfo plain() {
    api::PluginInfo p = facecat::entry("x", "Plain", {facecat::knob("gain", "Gain", -12.0f, 12.0f, 0.0f, "dB", "")},
                                       false);
    p.id = "urn:other:plain";
    p.vendor = "Someone";
    return p;
}

int choosing() {
    const Faceplate* f = faceplate_for(facecat::opto());
    CHECK(f != nullptr && std::string(f->kind) == "lume" && std::string(f->product) == "SN-LUME");
    CHECK(std::string(faceplate_for(facecat::fet())->kind) == "talon");
    CHECK(std::string(faceplate_for(facecat::passiveeq())->kind) == "aurea");
    // A format whose id is not the URI: the vendor and the name decide.
    api::PluginInfo vst = facecat::fet();
    vst.id = "ABCDEF0123456789";
    CHECK(faceplate_for(vst) != nullptr);
    vst.vendor = "Someone else";
    CHECK(faceplate_for(vst) == nullptr);
    // A parameter the panel carries is missing: no faceplate, the generic panel.
    api::PluginInfo cut = facecat::opto();
    cut.params.erase(cut.params.begin());
    CHECK(faceplate_for(cut) == nullptr);
    CHECK(faceplate_for(plain()) == nullptr);
    // Our names only on the panels.
    for (const Faceplate& each : faceplates()) CHECK(std::string(each.product).rfind("SN-", 0) == 0);
    return 0;
}

double position(ClarityRig& r, const char* key) {
    return r.inserts.panelValues().value(k(key)).toMap().value(k("position")).toDouble();
}
int step(ClarityRig& r, const char* key) {
    return r.inserts.panelValues().value(k(key)).toMap().value(k("step")).toInt();
}
void click(ClarityRig& r, QQuickItem* item, Qt::KeyboardModifiers mods = {}) {
    QTest::mouseClick(&r.view, Qt::LeftButton, mods, centre(item));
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

int panel() {
    ClarityRig r(2, {facecat::opto(), facecat::fet(), facecat::passiveeq(), plain()});
    CHECK(r.open("mix", 1600, 900));

    // SN-Lume leads its panel, which is as wide as a panel gets.
    r.show_panel(0);
    CHECK(r.inserts.panelFaceplate() == k("lume"));
    QQuickItem* lume = named(r.root, k("faceplate_lume"));
    QQuickItem* face = named(r.root, k("faceplateView"));
    CHECK(lume != nullptr && lume->isVisible() && face != nullptr && face->height() > 100);
    CHECK(face->width() > kPanelDefaultWidth);
    // Under it, only what it does not carry.
    CHECK(named(r.root, k("param_quality")) != nullptr && named(r.root, k("param_gain")) == nullptr);
    // It never runs past the panel's edge, whatever the scale.
    CHECK(std::fabs(rect_in(r.root, lume).width() - face->width()) < 1.0);

    // A knob: a drag up turns the parameter up.
    const double gain = position(r, "gain");
    drag_up(r, named(r.root, k("faceKnob_gain")), 40);
    CHECK(position(r, "gain") > gain + 0.05);
    // A bat toggle flips its two-step parameter, and back.
    CHECK(step(r, "mode") == 0);
    click(r, named(r.root, k("faceToggleArea_mode")));
    CHECK(step(r, "mode") == 1);
    click(r, named(r.root, k("faceToggleArea_mode")));
    CHECK(step(r, "mode") == 0);

    // The meter: no frame, no reading; a frame, and it names what it reads.
    QQuickItem* state = named(r.root, k("faceVuState"));
    QQuickItem* vu = named(r.root, k("faceVu"));
    CHECK(state != nullptr && vu != nullptr);
    CHECK(state->property("text").toString() == k("NO DATA") && !vu->property("valid").toBool());
    api::PluginTelemetry t;
    t.insert = r.inserts.controller().slot(0, 0).insert;
    t.sequence = 1;
    t.meter_mask = 0b111;
    t.meters = {6.0f, -12.0f, -16.0f};
    r.inserts.onTelemetry(t);
    QCoreApplication::processEvents();
    CHECK(vu->property("valid").toBool() && std::fabs(vu->property("value").toDouble() + 6.0) < 0.01);
    CHECK(state->property("text").toString() == k("GAIN REDUCTION"));
    // The selector turns the meter to the output: 0 VU at -18 dBFS.
    click(r, named(r.root, k("faceMeterSelect")));
    CHECK(std::fabs(vu->property("value").toDouble() - 2.0) < 0.01);

    // POWER is the insert's bypass.
    CHECK(!r.inserts.panelSlotInfo().value(k("bypass")).toBool());
    click(r, named(named(r.root, k("facePower")), k("faceToggleArea_host")));
    CHECK(r.inserts.panelSlotInfo().value(k("bypass")).toBool());

    // "Controls": the faceplate goes, every parameter is listed again.
    click(r, named(r.root, k("choice_panelView_1")));
    r.polish();
    CHECK(named(r.root, k("faceplate_lume")) == nullptr && named(r.root, k("param_gain")) != nullptr);
    // The choice is the panel's: opened again, it leads with the faceplate.
    r.inserts.closePanel();
    r.polish();

    // SN-Talon: the ratio buttons, Shift for every button in, and a knob
    // printed against its parameter.
    r.show_panel(1);
    CHECK(r.inserts.panelFaceplate() == k("talon") && named(r.root, k("faceplate_talon")) != nullptr);
    click(r, named(r.root, k("faceButton_ratio_2")));
    CHECK(step(r, "ratio") == 2);
    click(r, named(r.root, k("faceButton_ratio_0")), Qt::ShiftModifier);
    CHECK(step(r, "ratio") == 4);
    const double attack = position(r, "attack");
    drag_up(r, named(r.root, k("faceKnob_attack")), 30);
    CHECK(position(r, "attack") < attack - 0.05);
    r.inserts.closePanel();
    r.polish();

    // SN-Aurea: a selector by its printed position, then by its handle.
    r.show_panel(2);
    CHECK(r.inserts.panelFaceplate() == k("aurea") && named(r.root, k("faceplate_aurea")) != nullptr);
    click(r, named(r.root, k("faceSelectorMark_hf_freq_4")));
    CHECK(step(r, "hf_freq") == 4);
    QQuickItem* low = named(r.root, k("faceSelector_lf_freq"));
    const QPoint right_half = low->mapToScene(QPointF(low->width() * 0.8, low->height() / 2)).toPoint();
    QTest::mouseClick(&r.view, Qt::LeftButton, {}, right_half);
    r.settle();
    CHECK(step(r, "lf_freq") == 1);
    // It has no meter of its own: nothing to read as silence.
    CHECK(named(r.root, k("faceVu")) == nullptr);
    r.inserts.closePanel();
    r.polish();

    // Any other plug-in: no faceplate, no switch, the generic panel as before.
    r.show_panel(3);
    CHECK(r.inserts.panelFaceplate().isEmpty());
    CHECK(named(r.root, k("faceplateView"))->height() == 0);
    CHECK(!named(r.root, k("insertPanelView"))->isVisible());
    CHECK(named(r.root, k("param_gain")) != nullptr && named(r.root, k("param_gain"))->isVisible());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    sonora::ui::register_types();
    if (choosing()) return 1;
    std::printf("  choosing: ok\n");
    if (panel()) return 1;
    std::printf("faceplates: ok\n");
    return 0;
}
