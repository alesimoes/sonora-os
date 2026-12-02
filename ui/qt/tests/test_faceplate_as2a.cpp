// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AS-2A faceplate (FaceplateAs2a.qml, docs/plugins/faceplates/as-2a.md)
// and the reissue's rename to AS-2R:
//   - the catalog entry carries the ids of the plug-in's descriptor, in the
//     faceplate's order, and the faceplate is chosen for it and refused when
//     a control's parameter is missing; the reissue is AS-2R, a faceplate
//     of its own kind, never the same name twice;
//   - every control is on the panel, none listed again under it, and each
//     moves its parameter through the model (a knob by a drag, the three
//     toggles, the service strip), the strip folds;
//   - the needle follows the telemetry (gain reduction left of 0, output in
//     VU), rests on its stop with no frame, and rests when bypassed; the
//     lamp follows the lamp value and the click on it is the insert's bypass;
//   - the help page names every control the faceplate has.
#include <QGuiApplication>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <set>

#include "clarity_rig.h"
#include "plugin_faceplate.h"
#include "plugin_help_model.h"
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

bool near(double a, double b, double eps = 0.02) { return std::fabs(a - b) < eps; }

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
// The needle's smoothers run on frames; a test steps them by a span long enough to settle.
void run_needle(QQuickItem* meter) {
    QMetaObject::invokeMethod(meter, "advance", Q_ARG(QVariant, 5000));
}
void run_lamp(QQuickItem* lamp) { QMetaObject::invokeMethod(lamp, "advance", Q_ARG(QVariant, 5000)); }

void frame(ClarityRig& r, float gr, float out, float lamp, int sequence) {
    api::PluginTelemetry t;
    t.insert = r.inserts.controller().slot(0, 0).insert;
    t.sequence = static_cast<uint32_t>(sequence);
    t.meter_mask = 0b111;
    t.meters = {gr, out, lamp};
    r.inserts.onTelemetry(t);
    QCoreApplication::processEvents();
}

int catalog() {
    const api::PluginInfo a = facecat::as2a();
    // The knobs, the toggles, then the service strip; the first is the bundle's enable switch.
    const char* keys[] = {"lv2_enabled", "gain", "peak_reduction", "mode", "meter_mode", "sc_hp", "link", "mix",
                          "external_sc", "quality"};
    CHECK(a.params.size() == std::size(keys));
    for (std::size_t i = 0; i < a.params.size(); ++i) CHECK(a.params[i].key == keys[i]);
    CHECK(a.id == "urn:sonora:native:as2a" && a.name == "AS-2A");
    // The plan's ranges: gain -12 to +24 dB, peak reduction 0 to 100 %.
    CHECK(near(a.params[1].min, -12) && near(a.params[1].max, 24) && near(a.params[1].default_value, 0));
    CHECK(near(a.params[2].min, 0) && near(a.params[2].max, 100) && near(a.params[2].default_value, 70));
    CHECK(a.params[3].steps == 2 && a.params[4].steps == 2 && a.params[5].steps == 2);
    // The three meters: reduction, output, lamp.
    CHECK(a.meters.size() == 3 && a.meters[0].kind == static_cast<uint32_t>(api::PluginMeterKind::GainReduction) &&
          a.meters[1].kind == static_cast<uint32_t>(api::PluginMeterKind::OutputLevel) &&
          a.meters[2].kind == static_cast<uint32_t>(api::PluginMeterKind::Other));

    const Faceplate* f = faceplate_for(a);
    CHECK(f != nullptr && f->kind == "as2a" && f->product == "AS-2A" && f->native == "as2a");
    // The reissue is another plug-in with another name and its own faceplate.
    const Faceplate* old = faceplate_for(facecat::opto());
    CHECK(old != nullptr && old->kind == "lume" && old->product == "AS-2R" && facecat::opto().name == "AS-2R");
    CHECK(f != old);
    // A parameter the panel carries is missing: no faceplate, the generic panel.
    for (const char* gone : {"sc_hp", "meter_mode", "gain"}) {
        api::PluginInfo cut = a;
        for (auto it = cut.params.begin(); it != cut.params.end(); ++it)
            if (it->key == gone) { cut.params.erase(it); break; }
        CHECK(faceplate_for(cut) == nullptr);
    }
    // The mono bundle has the same faceplate.
    api::PluginInfo mono = a;
    mono.id = "urn:sonora:native:as2a-mono";
    mono.name = "AS-2A (mono)";
    CHECK(faceplate_for(mono) == f);
    return 0;
}

int panel() {
    ClarityRig r(1, {facecat::as2a()});
    CHECK(r.open("mix", 1600, 900));
    r.show_panel(0);
    CHECK(r.inserts.panelFaceplate() == k("as2a") && r.inserts.panelNative() == k("as2a"));
    QQuickItem* plate = named(r.root, k("faceplate_as2a"));
    CHECK(plate != nullptr && plate->isVisible() && plate->height() > 166);
    CHECK(named(plate, k("facePanelFinish")) != nullptr);

    // Every control is there; none is listed again under the faceplate.
    for (const char* each : {"as2aKnob_gain", "as2aKnob_peak_reduction", "as2aToggle_mode", "as2aToggle_meter_mode",
                             "as2aToggle_sc_hp", "as2aMeter", "as2aLamp", "as2aBadge", "as2aService",
                             "as2aPill_link", "as2aPill_external_sc", "face_mix"}) {
        QQuickItem* c = named(plate, k(each));
        if (c == nullptr) std::fprintf(stderr, "FAIL: no %s\n", each);
        CHECK(c != nullptr && c->isVisible());
        // Inside the panel's width, whatever the scale.
        const QRectF at = rect_in(r.root, c), whole = rect_in(r.root, plate);
        CHECK(at.left() >= whole.left() - 0.6 && at.right() <= whole.right() + 0.6);
    }
    for (const char* key : {"gain", "peak_reduction", "mode", "meter_mode", "sc_hp", "link", "mix", "external_sc",
                            "quality"})
        CHECK(named(r.root, k("param_") + k(key)) == nullptr);
    // The badge is decorative: no pointer events.
    CHECK(!named(plate, k("as2aBadge"))->isEnabled());

    // A knob: a drag up turns the parameter up.
    const double gain = position(r, "gain");
    drag_up(r, named(plate, k("as2aKnobHand_gain")), 40);
    CHECK(position(r, "gain") > gain + 0.05);
    const double pr = position(r, "peak_reduction");
    drag_up(r, named(plate, k("as2aKnobHand_peak_reduction")), 40);
    CHECK(position(r, "peak_reduction") > pr + 0.05);

    // The toggles flip their parameters, and back.
    for (const char* key : {"mode", "meter_mode", "sc_hp"}) {
        QQuickItem* area = named(plate, k("as2aToggleArea_") + k(key));
        QQuickItem* toggle = named(plate, k("as2aToggle_") + k(key));
        CHECK(area != nullptr && step(r, key) == 0 && !toggle->property("up").toBool());
        click(r, area);
        CHECK(step(r, key) == 1 && toggle->property("up").toBool());
        click(r, area);
        CHECK(step(r, key) == 0);
    }

    // The service strip: a pill flips its parameter, the tab folds the strip.
    const int link = step(r, "link");
    click(r, named(plate, k("as2aPillArea_link")));
    CHECK(step(r, "link") == 1 - link);
    const qreal open_height = plate->height();
    click(r, named(plate, k("as2aServiceTab")));
    CHECK(plate->height() < open_height && !named(plate, k("as2aPill_link"))->isVisible());
    click(r, named(plate, k("as2aServiceTab")));
    CHECK(near(plate->height(), open_height));
    return 0;
}

int needle_and_lamp() {
    ClarityRig r(1, {facecat::as2a()});
    CHECK(r.open("mix", 1600, 900));
    r.show_panel(0);
    QQuickItem* plate = named(r.root, k("faceplate_as2a"));
    QQuickItem* meter = named(plate, k("as2aMeter"));
    QQuickItem* lamp = named(plate, k("as2aLamp"));
    QQuickItem* caption = named(plate, k("as2aMeterCaption"));
    CHECK(meter != nullptr && lamp != nullptr && caption != nullptr);

    // No frame: the needle lies on its left stop and the dial says so, not "0 dB of reduction".
    CHECK(!meter->property("valid").toBool() && caption->property("text").toString() == k("NO DATA"));
    CHECK(near(meter->property("targetVu").toDouble(), -20));
    const double stop = meter->property("targetDeg").toDouble();

    // Gain reduction: the needle moves left as it grows.
    frame(r, 3.0f, -12.0f, 0.9f, 1);
    CHECK(meter->property("valid").toBool() && caption->property("text").toString() == k("GR"));
    CHECK(near(meter->property("targetVu").toDouble(), -3.0));
    const double three = meter->property("targetDeg").toDouble();
    frame(r, 12.0f, -12.0f, 0.9f, 2);
    const double twelve = meter->property("targetDeg").toDouble();
    CHECK(twelve < three && twelve > stop);
    // It reaches the target through the smoothers, not in one step.
    CHECK(meter->property("needleDeg").toDouble() != twelve);
    run_needle(meter);
    CHECK(near(meter->property("needleDeg").toDouble(), twelve, 0.05));
    CHECK(meter->property("readout").toString() == k("-12.0 dB"));
    // No reduction rests at 0, the right end of the black scale.
    frame(r, 0.0f, -12.0f, 0.9f, 3);
    run_needle(meter);
    CHECK(near(meter->property("targetVu").toDouble(), 0) && meter->property("needleDeg").toDouble() > three);
    // Past the arc it stops at -20.
    frame(r, 30.0f, -12.0f, 0.9f, 4);
    CHECK(near(meter->property("targetVu").toDouble(), -20));

    // METER: OUT reads the output level, 0 VU at -18 dBFS, and the dial says OUT.
    frame(r, 4.0f, -20.0f, 0.9f, 5);
    click(r, named(plate, k("as2aToggleArea_meter_mode")));
    CHECK(meter->property("mode").toInt() == 1 && caption->property("text").toString() == k("OUT"));
    CHECK(near(meter->property("targetVu").toDouble(), -2.0));
    frame(r, 4.0f, -6.0f, 0.9f, 6);
    CHECK(near(meter->property("targetVu").toDouble(), 3.0));
    click(r, named(plate, k("as2aToggleArea_meter_mode")));

    // The lamp follows the plug-in's lamp value, smoothly.
    frame(r, 4.0f, -12.0f, 0.95f, 7);
    CHECK(near(lamp->property("target").toDouble(), 0.95));
    run_lamp(lamp);
    CHECK(near(lamp->property("brightness").toDouble(), 0.95, 0.01));

    // The lamp is the insert's bypass; bypassed it is dark and the needle rests.
    CHECK(!r.inserts.panelSlotInfo().value(k("bypass")).toBool());
    click(r, named(plate, k("as2aLampArea")));
    CHECK(r.inserts.panelSlotInfo().value(k("bypass")).toBool());
    CHECK(near(lamp->property("target").toDouble(), 0) && meter->property("bypassed").toBool());
    CHECK(near(meter->property("targetVu").toDouble(), 0));
    run_lamp(lamp);
    CHECK(lamp->property("brightness").toDouble() < 0.01);
    click(r, named(plate, k("as2aLampArea")));
    CHECK(!r.inserts.panelSlotInfo().value(k("bypass")).toBool());
    return 0;
}

int help() {
    QString error;
    const QVariantMap page = PluginHelpModel::load(k("as2a"), &error);
    CHECK(!page.isEmpty() && error.isEmpty());
    CHECK(page.value(k("product")).toString() == k("AS-2A") && page.value(k("title")).toString().contains(k("AS-2A")));
    std::set<QString> keys;
    for (const QVariant& v : page.value(k("controls")).toList()) keys.insert(v.toMap().value(k("key")).toString());
    for (const char* key : {"gain", "peak_reduction", "mode", "meter_mode", "sc_hp", "link", "mix", "external_sc",
                            "quality"})
        CHECK(keys.count(k(key)) == 1);
    // The gain range of the plan, not the draft's +40.
    for (const QVariant& v : page.value(k("controls")).toList())
        if (v.toMap().value(k("key")).toString() == k("gain"))
            CHECK(v.toMap().value(k("range")).toString().contains(k("+24")));
    // The reissue's page is AS-2R.
    const QVariantMap old = PluginHelpModel::load(k("opto"), &error);
    CHECK(old.value(k("product")).toString() == k("AS-2R") && old.value(k("name")).toString() == k("AS-2R"));
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    sonora::ui::register_types();
    if (catalog() || help()) return 1;
    if (panel() || needle_and_lamp()) return 1;
    std::printf("faceplate_as2a: ok\n");
    return 0;
}
