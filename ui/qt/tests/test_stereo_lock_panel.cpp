// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Stereo Lock's faceplate (FaceplateStereoLock.qml, docs/plugins/as-stereo-lock.md)
// in the insert panel over a fake catalog entry:
//   - it is chosen for the processor, and refused when a parameter it carries is missing;
//   - the global knobs, the band knobs and switches move their parameters;
//   - a crossover marker is dragged, stops short of its neighbour, resets on a
//     double-click, and the strip headers follow it;
//   - a band the processor skips is dimmed and comes back on touch;
//   - the meters follow a fake telemetry feed: values, a NaN or missing
//     reading as "no reading", and the bypass.
#include <QGuiApplication>
#include <cmath>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>

#include <QQuickItem>

#include "clarity_rig.h"
#include "faceplate_words.h"
#include "plugin_faceplate.h"
#include "scenes/faceplate_catalog_stereo_lock.h"
#include "stereo_lock_layout.h"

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

double position(ClarityRig& r, const std::string& key) {
    return r.inserts.panelValues().value(k(key.c_str())).toMap().value(k("position")).toDouble();
}
int step(ClarityRig& r, const std::string& key) {
    return r.inserts.panelValues().value(k(key.c_str())).toMap().value(k("step")).toInt();
}
double hz_of(ClarityRig& r, int marker) { return stereo_lock_hz_of_position(position(r, stereo_lock_xover_key(marker))); }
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
QQuickItem* find(QQuickItem* root, const std::string& name) { return named(root, k(name.c_str())); }

int choosing() {
    const Faceplate* f = faceplate_for(facecat::stereo_lock());
    CHECK(f != nullptr && f->kind == "stereolock" && f->native == "stereo_lock" && f->product == "AS Stereo Lock");
    CHECK(f->required.size() == 110);
    // Every key the panel carries is a parameter of the entry; one missing, and it falls back to the generic panel.
    api::PluginInfo cut = facecat::stereo_lock();
    cut.params.pop_back();
    CHECK(faceplate_for(cut) == nullptr);
    // The 110 of the panel, bypass (the insert's own switch) and the bundle's enable.
    CHECK(facecat::stereo_lock().params.size() == 112);
    // The name is "AS Stereo Lock", Title Case (owner, 2026-12-07).
    CHECK(facecat::stereo_lock().name == "AS Stereo Lock");
    return 0;
}

int controls(ClarityRig& r, QQuickItem* plate) {
    for (const char* key : {"mix", "output", "strength", "window", "threshold"}) {
        QQuickItem* knob = find(plate, std::string("faceKnob_") + key);
        CHECK(knob != nullptr && knob->isVisible());
    }
    // A new insert is on the new law, which does not read these two.
    CHECK(step(r, "law") == 1 && !find(plate, "faceKnob_attack")->isVisible() && !find(plate, "faceKnob_release")->isVisible());
    for (int b = 0; b < 6; ++b) {
        CHECK(find(plate, "stereoLockStrip_" + std::to_string(b)) != nullptr);
        CHECK(find(plate, "stereoLockMeter_" + std::to_string(b)) != nullptr);
        CHECK(find(plate, "stereoLockSwitchArea_" + stereo_lock_band_key(b, "solo")) != nullptr);
        // Picked, a band has its controls in the row below.
        click(r, find(plate, "stereoLockPick_" + std::to_string(b)));
        CHECK(find(plate, "stereoLockStrip_" + std::to_string(b))->property("selected").toBool());
        for (const char* what : {"bal_depth", "max", "target", "depth", "range", "attack", "release", "comp_thr", "comp_ratio",
                                 "comp_att", "comp_rel", "comp_gain"}) {
            QQuickItem* knob = find(plate, "faceKnob_" + stereo_lock_band_key(b, what));
            CHECK(knob != nullptr && knob->isVisible());
        }
        CHECK(find(plate, "stereoLockSwitchArea_" + stereo_lock_band_key(b, "balance")) != nullptr);
    }
    for (int m = 0; m < 5; ++m) CHECK(find(plate, "stereoLockMarker_" + std::to_string(m)) != nullptr);

    // Defaults from plan section 5: band 1 on, 150-400 Hz, AMOUNT 60 %.
    CHECK(step(r, "b2_balance") == 1 && step(r, "b1_balance") == 0);
    CHECK(find(plate, "stereoLockRange_1")->property("text").toString() == k("150-400 Hz"));
    CHECK(find(plate, "stereoLockRange_0")->property("text").toString() == k("20-150 Hz"));
    CHECK(find(plate, "stereoLockRange_5")->property("text").toString() == k("12-20 kHz"));

    // A knob moves its parameter, a global one and a band's.
    click(r, find(plate, "stereoLockPick_1"));
    const double out = position(r, "output"), depth = position(r, "b2_depth");
    drag_up(r, find(plate, "faceKnob_output"), 40);
    CHECK(position(r, "output") > out + 0.05);
    drag_up(r, find(plate, "faceKnob_b2_depth"), 40);
    CHECK(position(r, "b2_depth") > depth + 0.05);
    // The CENTRE switch flips; Alt-click is the default.
    click(r, find(plate, "stereoLockPick_2"));
    click(r, find(plate, "stereoLockSwitchArea_b3_balance"));
    CHECK(step(r, "b3_balance") == 0);
    click(r, find(plate, "stereoLockSwitchArea_b3_balance"), Qt::AltModifier);
    CHECK(step(r, "b3_balance") == 1);
    // MONITOR and COMPRESS: one click, the choice printed there.
    click(r, find(plate, "stereoLockChoiceArea_monitor_3"));
    CHECK(step(r, "monitor") == 3);
    click(r, find(plate, "stereoLockChoiceArea_monitor_0"));
    click(r, find(plate, "stereoLockChoiceArea_b3_comp_2"));
    CHECK(step(r, "b3_comp") == 2 && step(r, "b2_comp") == 0);
    click(r, find(plate, "stereoLockChoiceArea_b3_comp_0"));
    return 0;
}

// LINK BANDS: one gesture moves the six bands, and one undo takes them back.
int linked(ClarityRig& r, QQuickItem* plate) {
    const double before = position(r, "b5_range");
    click(r, find(plate, "stereoLockPick_2"));
    click(r, find(plate, "stereoLockSwitchArea_link"));
    drag_up(r, find(plate, "faceKnob_b3_range"), 40);
    const double moved = position(r, "b3_range");
    CHECK(moved > before + 0.05);
    for (int b = 0; b < 6; ++b) CHECK(std::fabs(position(r, stereo_lock_band_key(b, "range")) - moved) < 1e-6);
    click(r, find(plate, "stereoLockChoiceArea_b3_comp_3"));
    for (int b = 0; b < 6; ++b) CHECK(step(r, stereo_lock_band_key(b, "comp")) == 3);
    click(r, find(plate, "stereoLockChoiceArea_b3_comp_0"));
    click(r, find(plate, "stereoLockSwitchArea_b3_solo"));
    CHECK(step(r, "b3_solo") == 1 && step(r, "b2_solo") == 0);
    click(r, find(plate, "stereoLockSwitchArea_b3_solo"));
    click(r, find(plate, "stereoLockSwitchArea_link"));
    drag_up(r, find(plate, "faceKnob_b3_range"), -40);
    CHECK(position(r, "b3_range") < moved - 0.05 && std::fabs(position(r, "b5_range") - moved) < 1e-6);
    return 0;
}

// An insert of an old session: the controls its law reads, and the button.
int old_law(ClarityRig& r, QQuickItem* plate) {
    r.inserts.paramStep(k("law"), 0);
    r.settle();
    r.polish();
    CHECK(find(plate, "faceKnob_attack")->isVisible() && !find(plate, "faceKnob_strength")->isVisible());
    click(r, find(plate, "stereoLockPick_1"));
    CHECK(find(plate, "faceKnob_b2_amount") != nullptr && find(plate, "faceKnob_b2_amount")->isVisible());
    CHECK(overlapping_words(r.root, plate, "stereo lock, old law") == 0);
    click(r, find(plate, "stereoLockConvert"));
    CHECK(step(r, "law") == 1);
    for (int b = 0; b < 6; ++b)
        CHECK(std::fabs(position(r, stereo_lock_band_key(b, "attack")) - stereo_lock_converted_attack(position(r, "attack"))) < 1e-4);
    CHECK(std::fabs(position(r, "b2_range") - stereo_lock_converted_range(0.6)) < 1e-4 && position(r, "b3_depth") == 0.0);
    CHECK(find(plate, "faceKnob_strength")->isVisible());
    return 0;
}

int band_off(ClarityRig& r, QQuickItem* plate) {
    // Band 0 ships with CENTRE off and DEPTH 0: the processor skips it, the strip is drawn at 55 %.
    QQuickItem* strip = find(plate, "stereoLockStrip_0");
    CHECK(std::fabs(strip->opacity() - 0.55) < 1e-9);
    click(r, find(plate, "stereoLockPick_0"));
    // Its controls stay live, and touching one brings the band back at once.
    click(r, find(plate, "stereoLockSwitchArea_b1_balance"));
    CHECK(step(r, "b1_balance") == 1 && strip->opacity() == 1.0);
    click(r, find(plate, "stereoLockSwitchArea_b1_balance"));
    CHECK(strip->opacity() < 0.6);
    // CENTRE off with a DEPTH above zero is not skipped.
    click(r, find(plate, "stereoLockPick_1"));
    click(r, find(plate, "stereoLockSwitchArea_b2_balance"));
    CHECK(step(r, "b2_balance") == 0 && find(plate, "stereoLockStrip_1")->opacity() == 1.0);
    click(r, find(plate, "stereoLockSwitchArea_b2_balance"));
    return 0;
}

int markers(ClarityRig& r, QQuickItem* plate) {
    QQuickItem* marker = find(plate, "stereoLockMarker_0");
    QQuickItem* area = find(plate, "stereoLockMarkerArea_0");
    CHECK(std::fabs(hz_of(r, 0) - 150.0) < 0.5);
    // Drag sideways: the crossover follows, the header of the strips either side too.
    const QPoint from = centre(area);
    QTest::mousePress(&r.view, Qt::LeftButton, {}, from);
    QTest::mouseMove(&r.view, from + QPoint(8, 0));
    QTest::mouseMove(&r.view, from + QPoint(24, 0));
    r.settle();
    CHECK(find(plate, "stereoLockMarkerPill")->isVisible());
    QTest::mouseRelease(&r.view, Qt::LeftButton, {}, from + QPoint(24, 0));
    r.settle();
    const double moved = hz_of(r, 0);
    CHECK(moved > 160.0 && moved < 400.0);
    CHECK(std::fabs(moved - std::round(moved)) < 0.01);  // 1 Hz steps (the position is the log of it)
    CHECK(find(plate, "stereoLockRange_0")->property("text").toString() == k(("20-" + std::to_string(std::lround(moved)) + " Hz").c_str()));
    CHECK(marker->x() > 0);

    // Dragged far past its neighbour (400 Hz): it stops 1/6 octave short of it, and the neighbour does not move.
    QTest::mousePress(&r.view, Qt::LeftButton, {}, centre(area));
    QTest::mouseMove(&r.view, centre(area) + QPoint(100, 0));
    QTest::mouseMove(&r.view, centre(area) + QPoint(500, 0));
    QTest::mouseRelease(&r.view, Qt::LeftButton, {}, centre(area));
    r.settle();
    CHECK(hz_of(r, 0) <= 400.0 / std::pow(2.0, 1.0 / 6.0) + 1.0 && hz_of(r, 0) > 300.0);
    CHECK(std::fabs(hz_of(r, 1) - 400.0) < 0.5);

    // Double-click: back to the default.
    QTest::mouseDClick(&r.view, Qt::LeftButton, {}, centre(area));
    r.settle();
    CHECK(std::fabs(hz_of(r, 0) - 150.0) < 0.5);
    return 0;
}

int meters(ClarityRig& r, QQuickItem* plate) {
    QQuickItem* m1 = find(plate, "stereoLockMeter_1");
    QQuickItem* m2 = find(plate, "stereoLockMeter_2");
    // No frame yet: no reading, never a zero.
    CHECK(m1->property("balanceText").toString() == k("--") && m1->property("corrText").toString() == k("--"));

    constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();
    api::PluginTelemetry t;
    t.insert = r.inserts.controller().slot(0, 0).insert;
    t.sequence = 1;
    // The readings are four curves, six points a series (stereo_lock_layout.h).
    std::vector<std::vector<float>> curves;
    for (int w = 0; w < kStereoLockCurves; ++w)
        curves.emplace_back(static_cast<std::size_t>(stereo_lock_series(w) * kStereoLockBands), 0.0f);
    const auto at = [&](int which, int series, int band) -> float& {
        return curves[static_cast<std::size_t>(which)][static_cast<std::size_t>(stereo_lock_point(series, band))];
    };
    // Band 2 (index 1): balance in +3.0 / out +0.5 dB, correlation in 0.36 / out 0.55.
    at(kStereoLockBalance, kStereoLockIn, 1) = 3.0f;
    at(kStereoLockBalance, kStereoLockOut, 1) = 0.5f;
    at(kStereoLockCorrelation, kStereoLockIn, 1) = 0.36f;
    at(kStereoLockCorrelation, kStereoLockOut, 1) = 0.55f;
    at(kStereoLockWidth, kStereoLockIn, 1) = -3.0f;
    at(kStereoLockWidth, kStereoLockOut, 1) = -5.5f;
    // Band 3 (index 2): NaN, no reading.
    for (int w = 0; w < kStereoLockCurves; ++w)
        for (int s = 0; s < stereo_lock_series(w); ++s) at(w, s, 2) = kNaN;
    t.curves = curves;
    r.inserts.onTelemetry(t);
    QCoreApplication::processEvents();
    CHECK(m1->property("balanceText").toString() == k("in +3.0  out +0.5"));
    CHECK(m1->property("corrText").toString() == k("in 0.36  out 0.55"));
    CHECK(m1->property("widthText").toString() == k("in -3.0  out -5.5"));
    CHECK(m2->property("balanceText").toString() == k("--") && m2->property("corrText").toString() == k("--"));
    QMetaObject::invokeMethod(m1, "advance", Q_ARG(double, 1000.0));
    CHECK(std::fabs(m1->property("shownBalanceIn").toDouble() - 3.0) < 1e-6);
    // The TARGET knob and the band's meter agree.
    CHECK(std::fabs(m1->property("target").toDouble() - 0.65) < 0.01);

    // A frame that carries no curve is no reading at all, not zeros.
    t.sequence = 2;
    t.curves.clear();
    r.inserts.onTelemetry(t);
    QCoreApplication::processEvents();
    CHECK(m1->property("balanceText").toString() == k("--") && m1->property("corrText").toString() == k("--"));
    t.sequence = 3;
    t.curves = curves;
    r.inserts.onTelemetry(t);
    QCoreApplication::processEvents();
    CHECK(m1->property("balanceText").toString() == k("in +3.0  out +0.5"));

    // Bypass (the panel's switch): the out values go, the in values stay.
    CHECK(!m1->property("bypassed").toBool());
    click(r, find(plate, "stereoLockSwitchArea_host"));
    CHECK(m1->property("bypassed").toBool());
    CHECK(m1->property("balanceText").toString() == k("in +3.0"));
    return 0;
}

// No two printed words of the panel overlap: a label drawn over a scale is unreadable (the
// names of the band knobs ran into the marks of the knobs beside them).
int words_do_not_overlap(ClarityRig& r, QQuickItem* plate) { return overlapping_words(r.root, plate, "stereo lock") == 0 ? 0 : 1; }

int panel() {
    ClarityRig r(1, {facecat::stereo_lock()});
    CHECK(r.open("mix", 1600, 900));
    r.show_panel(0);
    CHECK(r.inserts.panelFaceplate() == k("stereolock"));
    QQuickItem* plate = find(r.root, "faceplate_stereolock");
    CHECK(plate != nullptr && plate->isVisible());
    // The panel is as wide as every faceplate: the 1200 x 532 drawing sits inside it, scaled.
    CHECK(plate->width() == 900 && plate->height() == 415);  // 5U
    // The whole drawing, strips and meters included, sits inside the panel.
    const QRectF whole = rect_in(r.root, plate);
    for (int b = 0; b < 6; ++b) {
        const QRectF at = rect_in(r.root, find(plate, "stereoLockStrip_" + std::to_string(b)));
        CHECK(at.left() >= whole.left() && at.right() <= whole.right() && at.top() >= whole.top() && at.bottom() <= whole.bottom());
    }
    return words_do_not_overlap(r, plate) || controls(r, plate) || band_off(r, plate) || linked(r, plate) || markers(r, plate) || meters(r, plate) || old_law(r, plate);
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    sonora::ui::register_types();
    if (choosing() || panel()) return 1;
    std::printf("stereo_lock_panel: ok\n");
    return 0;
}
