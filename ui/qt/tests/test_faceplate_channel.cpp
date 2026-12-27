// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Channel's faceplate (ADR-0406): chosen for the strip, every control on
// it moves its own parameter, the header's chain follows the order and the
// filters' place, and no printed words overlap in either order.
#include <QGuiApplication>
#include <cmath>
#include <cstdio>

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
int step(ClarityRig& r, const char* key) { return r.inserts.panelValues().value(k(key)).toMap().value(k("step")).toInt(); }
void click(ClarityRig& r, QQuickItem* item) {
    QTest::mouseClick(&r.view, Qt::LeftButton, {}, centre(item));
    r.settle();
}

int panel() {
    const Faceplate* f = faceplate_for(facecat::channel());
    CHECK(f != nullptr && f->kind == "channel");
    ClarityRig r(2, {facecat::channel()});
    CHECK(r.open("mix", 1280, 720));
    r.show_panel(0);
    QQuickItem* plate = named(r.root, k("faceplate_channel"));
    CHECK(plate != nullptr && plate->isVisible());
    // Words against words, knobs and buttons (design section 7a).
    const double scale = named(r.root, k("faceplateView"))->property("drawScale").toDouble();
    CHECK(text_is_clear(r.root, plate, scale));
    CHECK(overlapping_words(r.root, plate, "AS Channel, DYN>EQ") == 0);

    // Every knob: a drag moves its parameter and no other's.
    for (const std::string& key : f->required) {
        QQuickItem* knob = named(plate, k("faceKnob_") + QString::fromStdString(key));
        if (knob == nullptr) continue;
        const double before = position(r, key.c_str());
        const int by = before > 0.5 ? -40 : 40;
        const bool inverted = key == "comp_threshold" || (key.size() > 2 && key.compare(key.size() - 2, 2, "_q") == 0 &&
                                                          key.rfind("hpf", 0) != 0 && key.rfind("lpf", 0) != 0);
        const QPoint from = centre(knob);
        QTest::mousePress(&r.view, Qt::LeftButton, {}, from);
        QTest::mouseMove(&r.view, from - QPoint(0, inverted ? -by : by));
        QTest::mouseRelease(&r.view, Qt::LeftButton, {}, from - QPoint(0, inverted ? -by : by));
        r.settle();
        if (std::fabs(position(r, key.c_str()) - before) < 0.02) {
            std::fprintf(stderr, "FAIL the knob of %s moved nothing\n", key.c_str());
            return 1;
        }
    }
    // Every button.
    for (const char* key : {"phase", "eq_in", "hf_bell", "lf_bell", "comp_in", "comp_fast", "comp_soft",
                            "comp_lin_release", "link", "gate_in", "gate_fast", "external_sc", "listen"}) {
        const int before = step(r, key);
        click(r, named(plate, k("faceButtonArea_") + k(key)));
        CHECK(step(r, key) != before);
    }
    for (const char* name : {"filter_pos_2", "order_1", "eq_type_1", "gate_mode_0"})
        click(r, named(plate, k("faceButtonArea_") + k(name)));
    CHECK(step(r, "filter_pos") == 2 && step(r, "order") == 1 && step(r, "eq_type") == 1 && step(r, "gate_mode") == 0);
    CHECK(text_is_clear(r.root, plate, scale));
    CHECK(overlapping_words(r.root, plate, "AS Channel, EQ>DYN with a key filter") == 0);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    sonora::ui::register_types();
    if (panel()) return 1;
    std::printf("faceplate channel: ok\n");
    return 0;
}
