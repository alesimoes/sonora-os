// SPDX-License-Identifier: GPL-3.0-or-later
//
// test_faceplates: The panel's controls under the hand, the equalizer's band strip, printed words.
#include "faceplates_common.h"

namespace faceplates {

int panel() {
    ClarityRig r(2, {facecat::opto(), facecat::fet(), facecat::passiveeq(), plain(),
                     facecat::rack_entry(face_racks().front())});
    CHECK(r.open("mix", 1600, 900));

    // SN-Lume leads its panel, which is as wide as a panel gets.
    r.show_panel(0);
    CHECK(r.inserts.panelFaceplate() == k("lume"));
    QQuickItem* lume = named(r.root, k("faceplate_lume"));
    QQuickItem* face = named(r.root, k("faceplateView"));
    CHECK(lume != nullptr && lume->isVisible() && face != nullptr && face->height() > 100);
    CHECK(face->width() > kPanelDefaultWidth);
    // Nothing it carries is listed again under it; quality is in the title strip.
    CHECK(named(r.root, k("param_quality")) == nullptr && named(r.root, k("param_gain")) == nullptr);
    // Nor the bundle's own enable switch: POWER is that, through the insert's bypass.
    CHECK(named(r.root, k("param_lv2_enabled")) == nullptr);
    QQuickItem* quality = named(r.root, k("insertPanelQuality"));
    CHECK(quality != nullptr && quality->isVisible() && quality->property("current").toInt() == 0);
    r.inserts.paramStep(k("quality"), 2);
    r.settle();
    CHECK(quality->property("current").toInt() == 2);
    // The panel has a finish of its own, drawn over the paint.
    QQuickItem* finish = named(lume, k("facePanelFinish"));
    CHECK(finish != nullptr && finish->isVisible());
    // It never runs past the panel's edge, whatever the scale.
    CHECK(std::fabs(rect_in(r.root, lume).width() - face->width()) < 1.0);

    // A knob: a drag up turns the parameter up.
    const double gain = position(r, "gain");
    drag_up(r, named(r.root, k("faceKnob_gain")), 40);
    CHECK(position(r, "gain") > gain + 0.05);
    // A double-click types a value on the knob itself; text that is no value stays open, marked.
    QQuickItem* gain_knob = named(r.root, k("faceKnob_gain"));
    QQuickItem* typer = named(r.root, k("faceTyper_gain"));
    QQuickItem* typed = named(r.root, k("faceTyperInput_gain"));
    CHECK(typer != nullptr && typed != nullptr && !typer->isVisible());
    CHECK(QTest::qWaitForWindowActive(&r.view));
    QTest::mouseDClick(&r.view, Qt::LeftButton, {}, centre(gain_knob));
    r.settle();
    CHECK(typer->isVisible() && typed->hasActiveFocus());
    CHECK(typed->property("text").toString() == r.inserts.panelValues().value(k("gain")).toMap().value(k("text")).toString());
    typed->setProperty("text", k("not a value"));
    QTest::keyClick(&r.view, Qt::Key_Return);
    r.settle();
    CHECK(typer->isVisible() && typer->property("bad").toBool());
    typed->setProperty("text", k("20"));
    QTest::keyClick(&r.view, Qt::Key_Return);
    r.settle();
    CHECK(!typer->isVisible());
    CHECK(r.inserts.panelValues().value(k("gain")).toMap().value(k("text")).toString().contains(k("20")));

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
    // The selector turns the meter to the output against +4 dBu, then +10
    // (0 dBu at -18 dBFS: -16 dBFS is 2 dBu).
    click(r, named(r.root, k("faceMeterSelect")));
    CHECK(std::fabs(vu->property("value").toDouble() + 2.0) < 0.01);
    CHECK(state->property("text").toString().contains(k("+4")));
    click(r, named(r.root, k("faceMeterSelect_0")));
    CHECK(std::fabs(vu->property("value").toDouble() + 8.0) < 0.01);
    click(r, named(r.root, k("faceMeterSelect_1")));
    CHECK(state->property("text").toString() == k("GAIN REDUCTION"));

    // POWER is the insert's bypass.
    CHECK(!r.inserts.panelSlotInfo().value(k("bypass")).toBool());
    click(r, named(named(r.root, k("facePower")), k("faceToggleArea_host")));
    CHECK(r.inserts.panelSlotInfo().value(k("bypass")).toBool());

    // "Controls": the faceplate goes, every parameter is listed again.
    click(r, named(r.root, k("choice_panelView_1")));
    r.polish();
    CHECK(named(r.root, k("faceplate_lume")) == nullptr && named(r.root, k("param_gain")) != nullptr);
    CHECK(named(r.root, k("param_lv2_enabled")) != nullptr && named(r.root, k("param_quality")) != nullptr);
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
    // The insert starts at 60 Hz, not at the port's default.
    const int low_before = step(r, "lf_freq");
    const QPoint right_half = low->mapToScene(QPointF(low->width() * 0.8, low->height() / 2)).toPoint();
    QTest::mouseClick(&r.view, Qt::LeftButton, {}, right_half);
    r.settle();
    CHECK(step(r, "lf_freq") == low_before + 1);
    // It has no meter of its own: nothing to read as silence.
    CHECK(named(r.root, k("faceVu")) == nullptr);
    // The mains knob makes the insert inactive, and active again; the fuse is a part.
    CHECK(named(r.root, k("faceFuse")) != nullptr);
    CHECK(r.inserts.panelSlotInfo().value(k("active")).toBool());
    click(r, named(r.root, k("faceMainsArea")));
    CHECK(!r.inserts.panelSlotInfo().value(k("active")).toBool());
    click(r, named(r.root, k("faceMainsArea")));
    CHECK(r.inserts.panelSlotInfo().value(k("active")).toBool());
    r.inserts.closePanel();
    r.polish();

    // A rack faceplate: laid out from its table, its name on it, its meter
    // there because the entry declares a gain reduction, a knob under the hand.
    r.show_panel(4);
    const FaceRack& first = face_racks().front();
    CHECK(r.inserts.panelFaceplate() == k("rack"));
    QQuickItem* rack = named(r.root, k("faceplate_rack"));
    CHECK(rack != nullptr && rack->isVisible());
    CHECK(named(rack, k("faceRackProduct"))->property("text").toString() == k(first.product));
    CHECK(named(rack, k("faceVu"))->isVisible() == first.meter);
    for (const FaceControl& c : first.controls) {
        QQuickItem* control = named(rack, (c.kind == FaceControlKind::Toggle ? k("faceToggle_")
                                           : c.kind == FaceControlKind::Selector || c.kind == FaceControlKind::Dial
                                                 ? k("faceSelector_") : k("face_")) +
                                              k(c.key));
        CHECK(control != nullptr && control->isVisible());
        // Every control is on the panel, none past its edge.
        const QRectF at = rect_in(r.root, control), panel_at = rect_in(r.root, rack);
        CHECK(at.left() >= panel_at.left() - 0.6 && at.right() <= panel_at.right() + 0.6 &&
              at.top() >= panel_at.top() - 0.6 && at.bottom() <= panel_at.bottom() + 0.6);
    }
    const std::string first_knob = first.controls.front().key;
    const double before = position(r, first_knob.c_str());
    drag_up(r, named(rack, k("faceKnob_") + k(first_knob.c_str())), 40);
    CHECK(position(r, first_knob.c_str()) > before + 0.05);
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

// The equalizer's second unit: one band's own controls at a time, the band
// picked by its tab or on the graph, and a band listened to is said on every one.
int band_strip() {
    const FaceRack* eq = nullptr;
    for (const FaceRack& r : face_racks())
        if (std::string(r.native) == "eq") eq = &r;
    CHECK(eq != nullptr && eq->tabs.size() == 8);
    ClarityRig r(2, {facecat::rack_entry(*eq), facecat::fet()});
    CHECK(r.open("mix", 1600, 900));
    r.show_panel(0);
    QQuickItem* strip = named(r.root, k("faceBandStrip"));
    QQuickItem* rack = named(r.root, k("faceplate_rack"));
    CHECK(strip != nullptr && strip->isVisible() && rack != nullptr);
    CHECK(rect_in(r.root, strip).top() >= rect_in(r.root, rack).bottom() - 0.6);
    CHECK(rect_in(r.root, strip).bottom() <= rect_in(r.root, named(r.root, k("faceplateView"))).bottom() + 1.0);
    // Nothing of it is listed again in the plain controls below.
    CHECK(named(r.root, k("param_bell1_range")) == nullptr);
    for (const FaceBandTab& t : eq->tabs) {
        click(r, named(strip, k("faceBandTab_") + QString::number(t.band)));
        CHECK(named(strip, k("faceBandName"))->property("text").toString() == k(t.name).toUpper());
        const QRectF panel_at = rect_in(r.root, strip);
        for (const FaceControl& c : eq->detail) {
            const QString kind = c.kind == FaceControlKind::Toggle     ? k("faceToggle_")
                                 : c.kind == FaceControlKind::Selector ? k("faceSelector_")
                                                                       : k("face_");
            QQuickItem* control = named(strip, kind + k(c.key));
            CHECK((control != nullptr) == (c.band == t.band));
            if (control == nullptr) continue;
            const QRectF at = rect_in(r.root, control);
            CHECK(at.left() >= panel_at.left() && at.right() <= panel_at.right() && at.top() >= panel_at.top() &&
                  at.bottom() <= panel_at.bottom());
        }
        CHECK(overlapping_words(r.root, strip, t.name) == 0);
    }
    click(r, named(strip, k("faceBandTab_6")));
    CHECK(!named(strip, k("faceBandListening"))->isVisible());
    click(r, named(strip, k("faceToggleArea_bell2_listen")));
    CHECK(step(r, "bell2_listen") == 1);
    click(r, named(strip, k("faceBandTab_3")));
    CHECK(named(strip, k("faceBandListening"))->isVisible());
    CHECK(named(strip, k("faceBandListening"))->property("text").toString().contains(k("B2")));
    const double range = position(r, "low_shelf_range");
    drag_up(r, named(strip, k("faceKnob_low_shelf_range")), 30);
    CHECK(position(r, "low_shelf_range") > range + 0.05);
    // A unit without one has no room left for it.
    r.inserts.closePanel();
    r.polish();
    r.show_panel(1);
    CHECK(named(r.root, k("faceBandStrip")) == nullptr);
    return 0;
}

// No two printed words overlap on any rack faceplate nor on the two drawn ones that carry a
// lot of lettering (AS-2A and AS Tube EQ): the whole panel is checked, every pair, all reported.
int words_clear() {
    std::vector<api::PluginInfo> entries = {facecat::opto(), facecat::passiveeq(), facecat::channel()};
    for (const FaceRack& f : face_racks()) entries.push_back(facecat::rack_entry(f));
    int bad = 0;
    for (const api::PluginInfo& entry : entries) {
        ClarityRig r(2, {entry});
        CHECK(r.open("mix", 1600, 900));
        r.show_panel(0);
        QQuickItem* plate = named(r.root, k("faceplateView"));
        CHECK(plate != nullptr);
        bad += overlapping_words(r.root, plate, entry.name.c_str());
    }
    CHECK(bad == 0);
    return 0;
}

}  // namespace faceplates
