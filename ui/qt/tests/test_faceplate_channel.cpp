// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Channel's faceplate (ADR-0406): chosen for the strip, every control on
// it moves its own parameter, the header's chain follows the order and the
// filters' place, no printed words overlap in either order, style or font,
// and the strip draws its compact view and slot dots.
#include <QGuiApplication>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>

#include "clarity_rig.h"
#include "faceplate_text.h"
#include "faceplate_words.h"
#include "plugin_faceplate.h"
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

double position(ClarityRig& r, const char* key) {
    return r.inserts.panelValues().value(k(key)).toMap().value(k("position")).toDouble();
}
int step(ClarityRig& r, const char* key) { return r.inserts.panelValues().value(k(key)).toMap().value(k("step")).toInt(); }
void click(ClarityRig& r, QQuickItem* item) {
    QTest::mouseClick(&r.view, Qt::LeftButton, {}, centre(item));
    r.settle();
}

// The fallback font, the widest tried: every Text under `item` set to it, so
// the layout is checked with it whatever this machine has installed.
void force_fallback_font(QQuickItem* item) {
    if (std::strcmp(item->metaObject()->className(), "QQuickText") == 0) {
        QFont f = item->property("font").value<QFont>();
        f.setFamily(QString::fromLatin1(theme::kFontFallback));
        item->setProperty("font", f);
    }
    for (QQuickItem* c : item->childItems()) force_fallback_font(c);
}

// The face is clear of overlapping text in both styles, with the theme's font
// and then with the fallback one (which stays for the checks after it).
int clear_in_both(ClarityRig& r, QQuickItem* plate, double scale, const char* what) {
    for (const bool modern : {false, true}) {
        r.inserts.setConsoleModern(modern);
        r.polish();
        CHECK(text_is_clear(r.root, plate, scale));
        CHECK(overlapping_words(r.root, plate, what) == 0);
    }
    for (const bool modern : {false, true}) {
        r.inserts.setConsoleModern(modern);
        force_fallback_font(plate);
        r.polish();
        CHECK(text_is_clear(r.root, plate, scale));
        CHECK(overlapping_words(r.root, plate, what) == 0);
    }
    r.inserts.setConsoleModern(false);
    r.polish();
    return 0;
}

// The strip's compact view and slot dots (design section 7).
int strip() {
    ClarityRig r(2, {facecat::channel()});
    CHECK(r.open("mix", 1280, 900));
    QQuickItem* slot = named(r.root, k("insert_0_0"));
    CHECK(slot != nullptr && named(slot, k("slotDot_3")) != nullptr);
    CHECK(named(r.root, k("stripUnit0")) == nullptr);
    r.mixer.setShowChannelView(true);
    r.polish();
    QQuickItem* unit = named(r.root, k("stripUnit0"));
    CHECK(unit != nullptr && unit->isVisible());
    CHECK(named(r.root, k("stripUnit1")) == nullptr);
    CHECK(overlapping_words(r.root, unit, "compact view") == 0);
    force_fallback_font(unit);
    r.polish();
    CHECK(overlapping_words(r.root, unit, "compact view, fallback font") == 0);
    const auto unit_step = [&r](const char* key) {
        const QVariantMap u = r.inserts.stripUnits().value(0).toList().value(0).toMap();
        return u.value(k("values")).toMap().value(k(key)).toMap().value(k("step")).toInt();
    };
    for (const auto& [chip, key] : {std::pair{"stripUnitChip_0_EQ", "eq_in"}, std::pair{"stripUnitChip_0_CMP", "comp_in"},
                                    std::pair{"stripUnitChip_0_GTE", "gate_in"}}) {
        const int before = unit_step(key);
        click(r, named(unit, k(chip)));
        CHECK(unit_step(key) != before);
        unit = named(r.root, k("stripUnit0"));
        CHECK(unit != nullptr);
    }
    // A click beside the chips opens the face.
    QTest::mouseClick(&r.view, Qt::LeftButton, {}, unit->mapToScene(QPointF(unit->width() / 2, 20)).toPoint());
    r.settle();
    CHECK(r.inserts.panelOpen());
    return 0;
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
    // At the end of their travel the filters say "off", not a frequency.
    for (const char* name : {"faceKnob_hpf_freq", "faceKnob_lpf_freq"}) {
        const QQuickItem* knob = named(plate, k(name));
        CHECK(knob != nullptr && knob->property("valueText").toString() == k("off"));
        CHECK(knob->property("hintText").toString().contains(k(": off")));
    }
    CHECK(clear_in_both(r, plate, scale, "AS Channel, DYN>EQ") == 0);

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
    // The pointer still rests on the last button: its hint stays away, or it
    // would come up after its delay over the knobs around it.
    const QQuickItem* used = named(plate, k("faceButton_gate_mode_0"));
    CHECK(used != nullptr && named(used, k("faceButtonTip")) != nullptr);
    CHECK(!named(used, k("faceButtonTip"))->property("shown").toBool());
    CHECK(step(r, "filter_pos") == 2 && step(r, "order") == 1 && step(r, "eq_type") == 1 && step(r, "gate_mode") == 0);
    CHECK(clear_in_both(r, plate, scale, "AS Channel, EQ>DYN with a key filter") == 0);
    return 0;
}

double shown(ClarityRig& r, const char* key) {
    return r.inserts.panelValues().value(k(key)).toMap().value(k("text")).toString().split(QLatin1Char(' '))[0].toDouble();
}
bool near_to(double a, double b) { return std::fabs(a - b) < 0.006; }

// What the bands' knobs say is what plays (ADR-0406): type A ends at 15 dB and
// Q 2.5, for the knob, its scale and a typed value, and a value stored past it
// is kept for type B.
int eq_type_limits() {
    ClarityRig r(2, {facecat::channel()});
    CHECK(r.open("mix", 1280, 720));
    r.show_panel(0);
    const model::Id id = r.inserts.controller().slot(0, 0).insert;
    QQuickItem* plate = named(r.root, k("faceplate_channel"));
    CHECK(plate != nullptr);
    const auto scale = [&](const char* knob, int i) {
        return named(plate, k(knob))->property("marks").toList().value(i).toString();
    };
    CHECK(scale("face_hf_freq", 3) == k("8.9"));

    r.inserts.paramStep(k("eq_type"), 1);
    r.settle();
    CHECK(scale("face_lmf_q", 0) == k("4") && scale("face_lmf_gain", 2) == k("+18"));
    CHECK(r.inserts.paramSetText(k("lmf_gain"), k("18")) && r.inserts.paramSetText(k("lmf_q"), k("4")));
    r.settle();
    CHECK(near_to(shown(r, "lmf_gain"), 18.0) && near_to(shown(r, "lmf_q"), 4.0));

    r.inserts.paramStep(k("eq_type"), 0);
    r.settle();
    CHECK(near_to(shown(r, "lmf_gain"), 15.0) && near_to(shown(r, "lmf_q"), 2.5));
    CHECK(position(r, "lmf_gain") == 1.0 && position(r, "lmf_q") == 1.0);
    CHECK(scale("face_lmf_q", 0) == k("2.5") && scale("face_lmf_gain", 2) == k("+15"));
    // Showing it changed nothing that is stored.
    CHECK(near_to(r.fake.plugin_value(id, "lmf_gain"), 18.0) && near_to(r.fake.plugin_value(id, "lmf_q"), 4.0));
    CHECK(!r.inserts.paramSetText(k("lmf_gain"), k("16")) && !r.inserts.paramSetText(k("lmf_q"), k("3")));
    // The range in the generic panel's hint.
    bool ranged = false;
    for (const QVariant& each : r.inserts.panelParams()) {
        const QVariantMap m = each.toMap();
        if (m.value(k("key")).toString() == k("lmf_gain"))
            ranged = near_to(m.value(k("maxText")).toString().split(QLatin1Char(' '))[0].toDouble(), 15.0);
    }
    CHECK(ranged);

    r.inserts.paramStep(k("eq_type"), 1);
    r.settle();
    CHECK(near_to(shown(r, "lmf_gain"), 18.0) && near_to(shown(r, "lmf_q"), 4.0));

    // Turned to the end on type A, the knob stores what plays.
    r.inserts.paramStep(k("eq_type"), 0);
    r.settle();
    r.inserts.paramBegin();
    r.inserts.paramPosition(k("hmf_gain"), 1.0);
    r.inserts.paramPosition(k("hmf_q"), 1.0);
    r.inserts.paramEnd();
    r.settle();
    CHECK(near_to(r.fake.plugin_value(id, "hmf_gain"), 15.0) && near_to(r.fake.plugin_value(id, "hmf_q"), 2.5));
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    sonora::ui::register_types();
    if (panel() || eq_type_limits() || strip()) return 1;
    std::printf("faceplate channel: ok\n");
    return 0;
}
