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
    CHECK(f->required.size() == 35);
    // Every key the panel carries is a parameter of the entry; one missing, and it falls back to the generic panel.
    api::PluginInfo cut = facecat::stereo_lock();
    cut.params.pop_back();
    CHECK(faceplate_for(cut) == nullptr);
    // Plan section 5: 36 parameters, bypass among them is the insert's own switch (35, bypass and the bundle's enable here).
    CHECK(facecat::stereo_lock().params.size() == 37);
    // The name is "AS Stereo Lock", Title Case (owner, 2026-12-07).
    CHECK(facecat::stereo_lock().name == "AS Stereo Lock");
    return 0;
}

int controls(ClarityRig& r, QQuickItem* plate) {
    for (const char* key : {"mix", "output", "attack", "release", "window", "threshold"}) {
        QQuickItem* knob = find(plate, std::string("faceKnob_") + key);
        CHECK(knob != nullptr && knob->isVisible());
    }
    for (int b = 0; b < 6; ++b) {
        CHECK(find(plate, "stereoLockStrip_" + std::to_string(b)) != nullptr);
        CHECK(find(plate, "stereoLockMeter_" + std::to_string(b)) != nullptr);
        for (const char* what : {"max", "target", "amount"})
            CHECK(find(plate, "faceKnob_" + stereo_lock_band_key(b, what)) != nullptr);
        CHECK(find(plate, "stereoLockSwitchArea_" + stereo_lock_band_key(b, "balance")) != nullptr);
    }
    for (int m = 0; m < 5; ++m) CHECK(find(plate, "stereoLockMarker_" + std::to_string(m)) != nullptr);

    // Defaults from plan section 5: band 1 on, 150-400 Hz, AMOUNT 60 %.
    CHECK(step(r, "b2_balance") == 1 && step(r, "b1_balance") == 0);
    CHECK(find(plate, "stereoLockRange_1")->property("text").toString() == k("150-400 Hz"));
    CHECK(find(plate, "stereoLockRange_0")->property("text").toString() == k("20-150 Hz"));
    CHECK(find(plate, "stereoLockRange_5")->property("text").toString() == k("12-20 kHz"));

    // A knob moves its parameter, a global one and a band's.
    const double out = position(r, "output"), amount = position(r, "b2_amount");
    drag_up(r, find(plate, "faceKnob_output"), 40);
    CHECK(position(r, "output") > out + 0.05);
    drag_up(r, find(plate, "faceKnob_b2_amount"), 40);
    CHECK(position(r, "b2_amount") > amount + 0.05);
    // The BAL switch flips; Alt-click is the default.
    click(r, find(plate, "stereoLockSwitchArea_b3_balance"));
    CHECK(step(r, "b3_balance") == 0);
    click(r, find(plate, "stereoLockSwitchArea_b3_balance"), Qt::AltModifier);
    CHECK(step(r, "b3_balance") == 1);
    return 0;
}

int band_off(ClarityRig& r, QQuickItem* plate) {
    // Band 0 ships with BAL off and AMOUNT 0: the processor skips it, the strip is drawn at 55 %.
    QQuickItem* strip = find(plate, "stereoLockStrip_0");
    CHECK(std::fabs(strip->opacity() - 0.55) < 1e-9);
    // Its controls stay live, and touching one brings the band back at once.
    click(r, find(plate, "stereoLockSwitchArea_b1_balance"));
    CHECK(step(r, "b1_balance") == 1 && strip->opacity() == 1.0);
    click(r, find(plate, "stereoLockSwitchArea_b1_balance"));
    CHECK(strip->opacity() < 0.6);
    // BAL off with an AMOUNT above zero is not skipped.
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
    // The readings are four curves of six points, one point a band (stereo_lock_layout.h).
    std::vector<std::vector<float>> curves(4, std::vector<float>(6, 0.0f));
    // Band 2 (index 1): balance in +3.0 / out +0.5 dB, correlation in 0.36 / out 0.55.
    curves[kStereoLockBalanceIn][1] = 3.0f;
    curves[kStereoLockBalanceOut][1] = 0.5f;
    curves[kStereoLockCorrIn][1] = 0.36f;
    curves[kStereoLockCorrOut][1] = 0.55f;
    // Band 3 (index 2): NaN, no reading.
    for (int w = 0; w < kStereoLockCurves; ++w) curves[w][2] = kNaN;
    t.curves = curves;
    r.inserts.onTelemetry(t);
    QCoreApplication::processEvents();
    CHECK(m1->property("balanceText").toString() == k("in +3.0  out +0.5"));
    CHECK(m1->property("corrText").toString() == k("in 0.36  out 0.55"));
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

// Every printed word, as the ink it covers on the panel: a Text item's box is its content,
// placed by its alignment inside the width it was given.
void words_under(QQuickItem* root, QQuickItem* item, std::vector<QRectF>& out, std::vector<QString>& names) {
    if (!item->isVisible() || item->opacity() <= 0.0) return;
    if (std::strcmp(item->metaObject()->className(), "QQuickText") == 0 && !item->property("text").toString().isEmpty()) {
        const double cw = item->property("contentWidth").toDouble(), ch = item->property("contentHeight").toDouble();
        const int align = item->property("horizontalAlignment").toInt();
        const double dx = align == Qt::AlignHCenter ? (item->width() - cw) / 2 : align == Qt::AlignRight ? item->width() - cw : 0;
        const QRectF at = rect_in(root, item);
        const double s = at.width() / std::max(1.0, item->width());
        out.push_back(QRectF(at.left() + dx * s, at.top(), cw * s, ch * s));
        names.push_back(item->property("text").toString());
    }
    for (QQuickItem* child : item->childItems()) words_under(root, child, out, names);
}

// No two printed words of the panel overlap: a label drawn over a scale is unreadable (the
// MAX, TARGET and AMOUNT names ran into the marks of the knobs beside them).
int words_do_not_overlap(ClarityRig& r, QQuickItem* plate) {
    std::vector<QRectF> boxes;
    std::vector<QString> names;
    words_under(r.root, plate, boxes, names);
    CHECK(boxes.size() > 100);
    for (size_t a = 0; a < boxes.size(); ++a) {
        for (size_t b = a + 1; b < boxes.size(); ++b) {
            const QRectF in = boxes[a].intersected(boxes[b]);
            if (in.width() > 0.5 && in.height() > 0.5) {
                std::fprintf(stderr, "words overlap: '%s' and '%s'\n", names[a].toUtf8().constData(), names[b].toUtf8().constData());
                return 1;
            }
        }
    }
    return 0;
}

int panel() {
    ClarityRig r(1, {facecat::stereo_lock()});
    CHECK(r.open("mix", 1600, 900));
    r.show_panel(0);
    CHECK(r.inserts.panelFaceplate() == k("stereolock"));
    QQuickItem* plate = find(r.root, "faceplate_stereolock");
    CHECK(plate != nullptr && plate->isVisible());
    // The panel is as wide as every faceplate: the 1200 x 400 drawing sits inside it, scaled.
    CHECK(plate->width() == 900 && plate->height() == 332);  // 4U, as FaceplateRack's 4-unit height
    // The whole drawing, strips and meters included, sits inside the panel.
    const QRectF whole = rect_in(r.root, plate);
    for (int b = 0; b < 6; ++b) {
        const QRectF at = rect_in(r.root, find(plate, "stereoLockStrip_" + std::to_string(b)));
        CHECK(at.left() >= whole.left() && at.right() <= whole.right() && at.top() >= whole.top() && at.bottom() <= whole.bottom());
    }
    return words_do_not_overlap(r, plate) || controls(r, plate) || band_off(r, plate) || markers(r, plate) || meters(r, plate);
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    sonora::ui::register_types();
    if (choosing() || panel()) return 1;
    std::printf("stereo_lock_panel: ok\n");
    return 0;
}
