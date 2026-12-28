// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Cab's cabinet panel (ADR-0417): it stands while CABINET is past OWN, a
// drag of the microphone sets "position" and "distance" once, the buttons
// reach the same parameters, an older cabinet offers less, and no printed
// words overlap for any cabinet.
#include <QGuiApplication>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "clarity_rig.h"
#include "faceplate_words.h"
#include "scenes/faceplate_catalog.h"
#include "theme.h"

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

// The parameters of plugins/native/cab/src/cab.cpp.
api::PluginInfo cabinet_plugin() {
    using facecat::choice;
    using facecat::knob;
    api::PluginParam position = choice("position", "Position", {"cap", "cap edge", "cone", "mid cone", "surround"}, "");
    position.default_value = 1.0f;
    // As the bundle's own entry says it: twelve choices with no widget named,
    // which the plain panel makes a knob.
    api::PluginParam cabinet = choice("cabinet", "Cabinet",
                                      {"own", "1x12 open", "2x12 open", "4x10 open", "4x12 vintage", "4x12 modern",
                                       "8x10 bass", "4x12 slant", "4x12 straight", "4x12 oversize", "2x12 combo",
                                       "2x12 closed"},
                                      "");
    cabinet.widget = static_cast<uint32_t>(api::PluginWidget::Auto);
    return facecat::entry(
        "cab", "AS Cab",
        {knob("output", "Output", -24.0f, 12.0f, 0.0f, "dB", ""), knob("mix", "Mix", 0.0f, 100.0f, 100.0f, "%", ""),
         facecat::toggle("trim", "Trim", 0.0f, ""), facecat::toggle("normalise", "Normalise", 0.0f, ""),
         cabinet,
         choice("mic", "Microphone", {"dynamic", "ribbon", "large dynamic", "condenser"}, ""), position,
         knob("low_cut", "Low cut", 20.0f, 500.0f, 20.0f, "Hz", ""),
         knob("high_cut", "High cut", 2000.0f, 20000.0f, 20000.0f, "Hz", ""),
         choice("speaker", "Speaker",
                {"matched", "broad 75", "warm 25", "forward 60", "tight 20", "bell 15", "solid 100"}, ""),
         knob("distance", "Distance", 0.0f, 30.0f, 2.5f, "cm", "")},
        false);
}

QVariantMap value(ClarityRig& r, const char* key) { return r.inserts.panelValues().value(k(key)).toMap(); }
int step(ClarityRig& r, const char* key) { return value(r, key).value(k("step")).toInt(); }
double position(ClarityRig& r, const char* key) { return value(r, key).value(k("position")).toDouble(); }

void click(ClarityRig& r, QQuickItem* item) {
    QTest::mouseClick(&r.view, Qt::LeftButton, {}, centre(item));
    r.settle();
}
void drag(ClarityRig& r, QPoint from, QPoint to) {
    QTest::mousePress(&r.view, Qt::LeftButton, {}, from);
    QTest::mouseMove(&r.view, (from + to) / 2);
    QTest::mouseMove(&r.view, to);
    QTest::mouseRelease(&r.view, Qt::LeftButton, {}, to);
    r.settle();
}

void force_fallback_font(QQuickItem* item) {
    if (std::strcmp(item->metaObject()->className(), "QQuickText") == 0) {
        QFont f = item->property("font").value<QFont>();
        f.setFamily(QString::fromLatin1(theme::kFontFallback));
        item->setProperty("font", f);
    }
    for (QQuickItem* c : item->childItems()) force_fallback_font(c);
}

int panel() {
    ClarityRig r(2, {cabinet_plugin()});
    CHECK(r.open("mix", 1280, 720));
    r.show_panel(0);
    CHECK(named(r.root, k("faceplate_cabs")) == nullptr);
    r.inserts.paramStep(k("cabinet"), 7);
    r.settle();
    r.polish();
    QQuickItem* plate = named(r.root, k("faceplate_cabs"));
    CHECK(plate != nullptr && plate->isVisible());
    CHECK(named(plate, k("choicebox_label_cabinet"))->property("text").toString() == k("4x12 slant"));
    CHECK(named(r.root, k("choiceitem_cabinet_11")) != nullptr);

    // A drag on the front: the nearest place by radius.
    QQuickItem* front = named(plate, k("faceCabFront"));
    QQuickItem* mic = named(plate, k("faceCabMic"));
    CHECK(front != nullptr && mic != nullptr);
    const double sx = front->property("speakerX").toDouble(), sy = front->property("speakerY").toDouble();
    const double out = front->property("speakerRadius").toDouble() * std::sqrt(0.5);
    const auto at = [&](double q) { return front->mapToScene(QPointF(sx + q * out, sy + q * out)).toPoint(); };
    drag(r, centre(mic), at(0.9));
    CHECK(step(r, "position") == 4);  // surround
    drag(r, centre(mic), at(0.02));
    CHECK(step(r, "position") == 0);  // cap

    // A drag in the side view: the distance, and nothing else.
    QQuickItem* side = named(plate, k("faceCabSideMic"));
    CHECK(side != nullptr);
    CHECK(std::fabs(position(r, "distance") - 2.5 / 30.0) < 0.01);
    const double per_cm = front->property("perCm").toDouble();
    const QPointF moved = side->mapToScene(QPointF(side->width() / 2 + 15.0 * per_cm, side->height() / 2));
    drag(r, centre(side), moved.toPoint());
    CHECK(std::fabs(position(r, "distance") - 17.5 / 30.0) < 0.05);
    CHECK(step(r, "position") == 0);

    // The same parameters in words.
    click(r, named(plate, k("faceCabSpot_3")));
    click(r, named(plate, k("faceCabMicChoice_3")));
    CHECK(step(r, "position") == 3 && step(r, "mic") == 3);
    CHECK(named(plate, k("faceCabPlate"))->isVisible());

    // Every cabinet, with the theme's font and then the fallback one.
    for (const bool fallback : {false, true}) {
        for (int cabinet = 1; cabinet <= 11; ++cabinet) {
            r.inserts.paramStep(k("cabinet"), cabinet);
            r.settle();
            if (fallback) force_fallback_font(plate);
            r.polish();
            CHECK(overlapping_words(r.root, plate, "AS Cab") == 0);
        }
    }

    // An older voicing: no distance, no fourth microphone, no places past the third.
    r.inserts.paramStep(k("cabinet"), 4);
    r.settle();
    r.polish();
    CHECK(!named(plate, k("faceCabPlate"))->isVisible());
    CHECK(!named(plate, k("faceCabBar_distance"))->isVisible());
    CHECK(!named(plate, k("faceCabSideMic"))->isVisible());
    CHECK(named(plate, k("faceCabMicChoice_3")) == nullptr && named(plate, k("faceCabSpot_4")) == nullptr);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    sonora::ui::register_types();
    if (panel() != 0) return 1;
    std::printf("faceplate cabs: ok\n");
    return 0;
}
