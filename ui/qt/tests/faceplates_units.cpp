// SPDX-License-Identifier: GPL-3.0-or-later
//
// test_faceplates: Units with a window or a meter of their own.
#include "faceplates_common.h"

namespace faceplates {

// AS Echo: the tape echo's own panel carries every parameter of the delay,
// SYNC flips the parameter and a knob answers a drag.
int echo_panel() {
    ClarityRig r(1, {facecat::echo()});
    CHECK(r.open("mix", 1600, 900));
    r.show_panel(0);
    CHECK(r.inserts.panelFaceplate() == k("echo") && named(r.root, k("faceplate_echo")) != nullptr);
    CHECK(named(r.root, k("param_mix")) == nullptr && named(r.root, k("param_feedback")) == nullptr);
    CHECK(step(r, "sync") == 0);
    click(r, named(named(r.root, k("faceplate_echo")), k("faceToggleArea_sync")));
    CHECK(step(r, "sync") == 1);
    const double feedback = position(r, "feedback");
    drag_up(r, named(r.root, k("faceKnob_feedback")), 40);
    CHECK(position(r, "feedback") > feedback + 0.05);
    // WEAR belongs to TAPE: drawn there and nowhere else. A new insert starts
    // on Tape (insert_fresh_params.h), not at the port's Digital.
    QQuickItem* plate = named(r.root, k("faceplate_echo"));
    CHECK(named(plate, k("faceSelector_character")) != nullptr);
    CHECK(step(r, "character") == 2 && named(plate, k("face_wear"))->isVisible());
    r.inserts.paramStep(k("character"), 0);
    r.settle();
    CHECK(!named(plate, k("face_wear"))->isVisible());
    return 0;
}

// AS Tape: every parameter of the tape machine is on its own panel, inside
// it; the record and repro meters read the input and the output; wow and
// flutter are dim while Motion is off, and the motion lamp says so.
int tape_panel() {
    ClarityRig r(1, {facecat::tape()});
    CHECK(r.open("mix", 1600, 900));
    r.show_panel(0);
    QQuickItem* plate = named(r.root, k("faceplate_tape"));
    CHECK(r.inserts.panelFaceplate() == k("tape") && plate != nullptr);
    const QRectF panel_at = rect_in(r.root, plate);
    for (const char* key : {"drive", "output", "bump", "wow", "flutter", "motion", "speed", "eq", "quality", "voicing"}) {
        CHECK(named(r.root, k("param_") + k(key)) == nullptr);
        QQuickItem* c = named(plate, k("face_") + k(key));
        if (c == nullptr) c = named(plate, k("faceSelector_") + k(key));
        if (c == nullptr) c = named(plate, k("faceToggle_") + k(key));
        CHECK(c != nullptr && c->isVisible());
        const QRectF at = rect_in(r.root, c);
        CHECK(at.left() >= panel_at.left() - 0.6 && at.right() <= panel_at.right() + 0.6 &&
              at.top() >= panel_at.top() - 0.6 && at.bottom() <= panel_at.bottom() + 0.6);
    }
    // Two meters: no frame, no reading; a frame, each reads its own level.
    QQuickItem* in = named(plate, k("faceVuIn"));
    QQuickItem* out = named(plate, k("faceVu"));
    CHECK(in != nullptr && out != nullptr && !in->property("valid").toBool() && !out->property("valid").toBool());
    api::PluginTelemetry t;
    t.insert = r.inserts.controller().slot(0, 0).insert;
    t.sequence = 1;
    t.meter_mask = 0b11;
    t.meters = {-20.0f, -10.0f};
    r.inserts.onTelemetry(t);
    QCoreApplication::processEvents();
    CHECK(in->property("valid").toBool() && std::fabs(in->property("value").toDouble() + 6.0) < 0.01);
    CHECK(out->property("valid").toBool() && std::fabs(out->property("value").toDouble() - 4.0) < 0.01);
    // Motion off: wow and flutter dim, the lamp dark; on: both lit.
    QQuickItem* wow = named(plate, k("face_wow"));
    QQuickItem* lamp = named(plate, k("faceMotionLamp"));
    CHECK(step(r, "motion") == 0 && wow->opacity() < 0.5 && !lamp->property("lit").toBool());
    click(r, named(plate, k("faceToggleArea_motion")));
    CHECK(step(r, "motion") == 1 && wow->opacity() > 0.99 && lamp->property("lit").toBool());
    // The selectors by their printed positions, a knob by a drag.
    click(r, named(plate, k("faceSelectorMark_speed_2")));
    CHECK(step(r, "speed") == 2);
    click(r, named(plate, k("faceSelectorMark_eq_1")));
    CHECK(step(r, "eq") == 1);
    click(r, named(plate, k("faceSelectorMark_quality_1")));
    CHECK(step(r, "quality") == 1);
    const double drive = position(r, "drive");
    drag_up(r, named(plate, k("faceKnob_drive")), 40);
    CHECK(position(r, "drive") > drive + 0.05);
    // The IN switch is the insert's bypass, and the pilot lamp follows it.
    CHECK(named(plate, k("faceLamp"))->property("lit").toBool());
    click(r, named(named(plate, k("facePower")), k("faceToggleArea_host")));
    CHECK(r.inserts.panelSlotInfo().value(k("bypass")).toBool());
    CHECK(!named(plate, k("faceLamp"))->property("lit").toBool());
    return 0;
}

// AS De-Hum: the panel draws the lamp, the readout and the comb window.
int dehum_panel() {
    ClarityRig r(1, {facecat::dehum()});
    CHECK(r.open("mix", 1600, 900));
    r.show_panel(0);
    CHECK(r.inserts.panelFaceplate() == k("dehum"));
    CHECK(named(r.root, k("faceplate_dehum")) != nullptr);
    CHECK(named(r.root, k("dehumLamp")) != nullptr && named(r.root, k("dehumReadout")) != nullptr);
    CHECK(named(r.root, k("dehumTop")) != nullptr && named(r.root, k("dehumLearn")) != nullptr);
    QQuickItem* plate = named(r.root, k("faceplate_dehum"));
    QQuickItem* lamp = named(plate, k("dehumLamp"));
    QQuickItem* readout = named(plate, k("dehumReadout"));
    QQuickItem* top = named(plate, k("dehumTop"));
    // No frame: searching, no reading, TOP at its 8 kHz (the window's right edge).
    CHECK(readout->property("text").toString() == QString("--.--- Hz"));
    CHECK(lamp->property("color").value<QColor>() == QColor("#5a2220"));
    CHECK(std::fabs(top->x() - (330.0 - 1.0)) < 1.0);
    // A frame: f0 60.010 Hz, 100 harmonics, locked: the lamp is green and the readout says so.
    api::PluginTelemetry t;
    t.insert = r.inserts.controller().slot(0, 0).insert;
    t.sequence = 1;
    t.meter_mask = 0b11111;
    t.meters = {-20.0f, -20.0f, 60.01f, 100.0f, 2.0f};
    r.inserts.onTelemetry(t);
    QCoreApplication::processEvents();
    CHECK(readout->property("text").toString() == QString("60.010 Hz"));
    CHECK(lamp->property("color").value<QColor>() == QColor("#5be37a"));
    // Track: TOP is where it was set. Notch: it is drawn clamped to 32 x f0 (1920 Hz at 60 Hz).
    CHECK(std::fabs(top->x() - (330.0 - 1.0)) < 1.0);
    click(r, named(plate, k("faceToggleArea_mode")));
    QCoreApplication::processEvents();
    CHECK(step(r, "mode") == 1);
    CHECK(std::fabs(top->x() - (32.0 * 60.01 / 8000.0 * 330.0 - 1.0)) < 1.0);
    // LEARN is momentary: held while pressed, back to 0 on release.
    QQuickItem* learn = named(plate, k("dehumLearn"));
    CHECK(step(r, "learn") == 0);
    QTest::mousePress(&r.view, Qt::LeftButton, {}, centre(learn));
    r.settle();
    CHECK(step(r, "learn") == 1);
    QTest::mouseRelease(&r.view, Qt::LeftButton, {}, centre(learn));
    r.settle();
    CHECK(step(r, "learn") == 0);
    return 0;
}

// AS Bass Mono: the curve window sits on the panel beside every control, and
// follows them: a knob turned moves the curve's input, the unit's bypass
// flattens it.
int bass_mono_panel() {
    const FaceRack* bm = nullptr;
    for (const FaceRack& r : face_racks())
        if (std::string(r.native) == "bass_mono") bm = &r;
    CHECK(bm != nullptr && std::string(bm->curve) == "bass_mono");
    ClarityRig r(2, {facecat::rack_entry(*bm)});
    CHECK(r.open("mix", 1600, 900));
    r.show_panel(0);
    QQuickItem* rack = named(r.root, k("faceplate_rack"));
    QQuickItem* window = named(rack, k("faceBassMonoWindow"));
    QQuickItem* curve = named(rack, k("faceBassMonoCurve"));
    CHECK(rack != nullptr && window != nullptr && window->isVisible() && curve != nullptr);
    // The controls and the window: all on the panel, none over the window.
    const QRectF panel_at = rect_in(r.root, rack), window_at = rect_in(r.root, window);
    CHECK(window_at.left() >= panel_at.left() && window_at.right() <= panel_at.right() &&
          window_at.top() >= panel_at.top() && window_at.bottom() <= panel_at.bottom());
    for (const FaceControl& c : bm->controls) {
        QQuickItem* control = named(rack, (c.kind == FaceControlKind::Dial     ? k("faceSelector_")
                                           : c.kind == FaceControlKind::Toggle ? k("faceToggle_")
                                                                               : k("face_")) +
                                              k(c.key));
        CHECK(control != nullptr && control->isVisible());
        const QRectF at = rect_in(r.root, control);
        CHECK(at.left() >= panel_at.left() && at.right() <= panel_at.right() && !at.intersects(window_at));
    }
    CHECK(std::fabs(curve->property("freqPosition").toDouble() - position(r, "freq")) < 1e-9);
    const double before = position(r, "freq");
    drag_up(r, named(rack, k("faceKnob_freq")), 40);
    CHECK(position(r, "freq") > before + 0.05);
    CHECK(std::fabs(curve->property("freqPosition").toDouble() - position(r, "freq")) < 1e-9);
    // A new insert is on Clean, folded at the dial (ADR-0388), and the window follows the switch.
    CHECK(curve->property("slopeStep").toInt() == 4 && curve->property("cleanOnDial").toBool());
    const QString at_dial = curve->property("foldText").toString();
    click(r, named(rack, k("faceToggleArea_clean_law")));
    CHECK(!curve->property("cleanOnDial").toBool() && curve->property("foldText").toString() != at_dial);
    // No frame yet: no reading, never a zero.
    CHECK(named(rack, k("faceBassMonoCorr"))->property("text").toString() == k("low-end correlation  -- in, -- out"));
    CHECK(!curve->property("bypassed").toBool());
    click(r, named(named(r.root, k("facePower")), k("faceToggleArea_host")));
    CHECK(curve->property("bypassed").toBool());
    return 0;
}

// AS Tuner and AS Imager: the display that reads the plug-in's meters is on
// the panel, inside it, clear of every control, and shows dashes, never a
// value, while no frame has come.
int meter_windows() {
    const struct {
        const char *native, *window, *figure;
    } cases[] = {{"tuner", "faceTunerWindow", "faceTunerHeard"}, {"imager", "faceImagerWindow", "faceImagerCorrelation"}};
    for (const auto& c : cases) {
        const FaceRack* rack = nullptr;
        for (const FaceRack& f : face_racks())
            if (std::string(f.native) == c.native) rack = &f;
        CHECK(rack != nullptr && std::string(rack->curve) == c.native);
        ClarityRig r(2, {facecat::rack_entry(*rack)});
        CHECK(r.open("mix", 1600, 900));
        r.show_panel(0);
        QQuickItem* plate = named(r.root, k("faceplate_rack"));
        QQuickItem* window = named(plate, k(c.window));
        CHECK(plate != nullptr && window != nullptr && window->isVisible());
        const QRectF panel_at = rect_in(r.root, plate), window_at = rect_in(r.root, window);
        CHECK(panel_at.adjusted(-0.6, -0.6, 0.6, 0.6).contains(window_at));
        for (const FaceControl& f : rack->controls) {
            const char* kind = f.kind == FaceControlKind::Toggle ? "faceToggle_"
                               : f.kind == FaceControlKind::Selector || f.kind == FaceControlKind::Dial ? "faceSelector_"
                                                                                                        : "face_";
            QQuickItem* control = named(plate, k(kind) + k(f.key));
            CHECK(control != nullptr && control->isVisible());
            CHECK(!rect_in(r.root, control).intersects(window_at));
        }
        QQuickItem* figure = named(window, k(c.figure));
        CHECK(figure != nullptr && figure->property("text").toString() == k("--"));
    }
    return 0;
}

}  // namespace faceplates
