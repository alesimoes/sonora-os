// SPDX-License-Identifier: GPL-3.0-or-later
//
// The faceplates ADR-0390 changed: AS De-esser's (what is on it and what is
// left to the list, the control that changes with the detection, the
// sibilance bar) and AS Tube EQ's second rack.
#include <QGuiApplication>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <set>
#include <sstream>
#include <string>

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

// AS De-esser (ADR-0390): what is off the panel is exactly the fine controls,
// left to the list beside it; SENSITIVITY and THRESHOLD share one place, each
// with its detection; SENSITIVITY turns against its parameter; CUT goes with
// BAND; the sibilance bar reads "--" without data, not a quiet level.
int deesser_panel() {
    const FaceRack* de = nullptr;
    for (const FaceRack& each : face_racks())
        if (std::string(each.native) == "deesser") de = &each;
    CHECK(de != nullptr && std::string(de->trigger) == "sibilance");
    std::set<std::string> carried;
    for (const FaceControl& c : de->controls) carried.insert(c.key);
    std::ifstream file(SONORA_SOURCE_DIR "/plugins/native/deesser/src/deesser.cpp");
    std::stringstream text;
    text << file.rdbuf();
    const std::string source = text.str();
    for (const char* key : {"q", "ratio", "knee", "attack", "link"}) {
        CHECK(source.find("{\"" + std::string(key) + "\"") != std::string::npos);
        CHECK(carried.count(key) == 0);
    }
    for (const char* key : {"mode", "frequency", "threshold", "range", "release", "output", "listen", "detect",
                            "sensitivity", "shape", "listen_removed"})
        CHECK(carried.erase(key) == 1);
    CHECK(carried.empty());

    ClarityRig r(2, {facecat::rack_entry(*de)});
    CHECK(r.open("mix", 1600, 900));
    r.show_panel(0);
    QQuickItem* rack = named(r.root, k("faceplate_rack"));
    CHECK(rack != nullptr);
    const auto choose = [&](const char* key, double position) {
        r.inserts.paramBegin();
        r.inserts.paramPosition(k(key), position);
        r.inserts.paramEnd();
        r.settle();
    };
    QQuickItem* threshold = named(rack, k("faceKnob_threshold"));
    QQuickItem* sensitivity = named(rack, k("faceKnob_sensitivity"));
    CHECK(threshold != nullptr && sensitivity != nullptr);
    choose("detect", 0.0);
    CHECK(threshold->isVisible() && !sensitivity->isVisible());
    const QPointF place = rect_in(r.root, threshold).center();
    choose("detect", 1.0);
    r.polish();
    CHECK(!threshold->isVisible() && sensitivity->isVisible());
    const QPointF here = rect_in(r.root, sensitivity).center();
    CHECK(std::fabs(here.x() - place.x()) < 1.0 && std::fabs(here.y() - place.y()) < 1.0);
    const double before = position(r, "sensitivity");
    drag_up(r, sensitivity, 30);
    CHECK(position(r, "sensitivity") < before - 0.05);

    QQuickItem* cut = named(rack, k("faceSelector_shape"));
    CHECK(cut != nullptr);
    choose("mode", 0.0);
    CHECK(cut->isVisible());
    choose("mode", 1.0);
    CHECK(!cut->isVisible());

    QQuickItem* bar = named(rack, k("faceTriggerBar"));
    QQuickItem* vu = named(rack, k("faceVu"));
    CHECK(bar != nullptr && bar->isVisible() && vu != nullptr && vu->isVisible());
    CHECK(!rect_in(r.root, bar).intersects(rect_in(r.root, vu)));
    const QRectF bar_at = rect_in(r.root, bar), panel_at = rect_in(r.root, rack);
    CHECK(bar_at.bottom() <= panel_at.bottom() && bar_at.right() <= panel_at.right());
    CHECK(named(bar, k("faceTriggerText"))->property("text").toString() == k("--"));
    return 0;
}

// AS Tube EQ's second rack (ADR-0390): every control of the mid section is on
// the one panel, under the program section, and moves its own parameter.
int tube_eq_mid_rack() {
    ClarityRig r(2, {facecat::passiveeq()});
    CHECK(r.open("mix", 1600, 1100));
    r.show_panel(0);
    QQuickItem* plate = named(r.root, k("faceplate_aurea"));
    QQuickItem* mid = named(r.root, k("faceAureaMid"));
    CHECK(plate != nullptr && mid != nullptr && mid->isVisible());
    const QRectF plate_at = rect_in(r.root, plate), mid_at = rect_in(r.root, mid);
    CHECK(mid_at.bottom() <= plate_at.bottom() + 0.6);
    CHECK(rect_in(r.root, named(plate, k("faceSelector_lf_freq"))).bottom() <= mid_at.top());
    for (const char* name : {"faceToggle_mid_in", "faceSelector_mid_lo_freq", "face_mid_lo_boost",
                             "faceSelector_mid_dip_freq", "face_mid_dip", "faceSelector_mid_hi_freq",
                             "face_mid_hi_boost"}) {
        QQuickItem* control = named(mid, k(name));
        CHECK(control != nullptr && control->isVisible() && mid_at.contains(rect_in(r.root, control)));
    }
    click(r, named(mid, k("faceSelectorMark_mid_dip_freq_10")));
    CHECK(step(r, "mid_dip_freq") == 10);
    click(r, named(mid, k("faceSelectorMark_mid_lo_freq_3")));
    CHECK(step(r, "mid_lo_freq") == 3);
    const double before = position(r, "mid_dip");
    drag_up(r, named(mid, k("faceKnob_mid_dip")), 40);
    CHECK(position(r, "mid_dip") > before + 0.05);
    CHECK(step(r, "mid_in") == 1 && mid->property("inCircuit").toBool());
    click(r, named(mid, k("faceToggleArea_mid_in")));
    CHECK(step(r, "mid_in") == 0 && !mid->property("inCircuit").toBool());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    sonora::ui::register_types();
    if (deesser_panel() || tube_eq_mid_rack()) return 1;
    std::printf("faceplates of the de-esser and the tube EQ: ok\n");
    return 0;
}
