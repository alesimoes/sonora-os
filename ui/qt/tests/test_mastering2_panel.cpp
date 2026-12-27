// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AS Mastering faceplate (FaceplateMastering2.qml) in the insert panel
// over a catalog entry with the console's own parameters:
//   - chosen for the processor, refused when one parameter is missing;
//   - it carries every parameter: the generic list under it is empty;
//   - each of the fourteen stages opens a panel whose controls are all on it,
//     each with its value, at 1280 x 720 without scrolling;
//   - a control moved by hand makes its stage manual, the stage's own switch
//     too, a taste control and a value from elsewhere do not;
//   - the readings follow the telemetry and say "--" without it;
//   - no two printed words overlap, whichever stage is open.
#include <QGuiApplication>
#include <QQmlContext>
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "clarity_rig.h"
#include "faceplate_words.h"
#include "mastering2_layout.h"
#include "plugin_faceplate.h"
#include "scenes/faceplate_catalog_mastering2.h"
#ifdef SONORA_UI_MASTER_CONSOLE
#include "master_console_controller.h"
#endif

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

int step(ClarityRig& r, const char* key) {
    return r.inserts.panelValues().value(k(key)).toMap().value(k("step")).toInt();
}
double position(ClarityRig& r, const char* key) {
    return r.inserts.panelValues().value(k(key)).toMap().value(k("position")).toDouble();
}
QQuickItem* find(QQuickItem* root, const std::string& name) { return named(root, k(name.c_str())); }
QString text(QQuickItem* root, const std::string& name) {
    QQuickItem* i = find(root, name);
    return i == nullptr ? k("(missing)") : i->property("text").toString();
}
void click_at(ClarityRig& r, QPoint at) {
    QTest::mouseClick(&r.view, Qt::LeftButton, {}, at);
    r.settle();
    r.polish();
}
void drag_up(ClarityRig& r, QQuickItem* item, int by) {
    const QPoint from = centre(item);
    QTest::mousePress(&r.view, Qt::LeftButton, {}, from);
    QTest::mouseMove(&r.view, from - QPoint(0, by / 2));
    QTest::mouseMove(&r.view, from - QPoint(0, by));
    QTest::mouseRelease(&r.view, Qt::LeftButton, {}, from - QPoint(0, by));
    r.settle();
}
// On the tile's number, clear of its two buttons.
void open_stage(ClarityRig& r, QQuickItem* plate, int stage) {
    QQuickItem* tile = find(plate, "m2Tile_" + std::to_string(stage));
    click_at(r, tile->mapToScene(QPointF(tile->width() / 2, 10)).toPoint());
}

int choosing() {
    const Faceplate* f = faceplate_for(facecat::mastering2());
    CHECK(f != nullptr && f->kind == "mastering2" && f->native == "mastering2" && f->product == "AS Mastering");
    // Every parameter but the console's bypass and the bundle's enable switch.
    CHECK(f->required.size() + 2 == facecat::mastering2().params.size());
    api::PluginInfo cut = facecat::mastering2();
    cut.params.pop_back();
    CHECK(faceplate_for(cut) == nullptr);
    return 0;
}

int stages(ClarityRig& r, QQuickItem* plate) {
    // What the faceplate says it carries is what the table asks of the entry.
    std::vector<std::string> covered;
    for (const QVariant& v : plate->property("covered").toList()) covered.push_back(v.toString().toStdString());
    std::vector<std::string> keys = mastering2_keys();
    std::sort(covered.begin(), covered.end());
    std::sort(keys.begin(), keys.end());
    CHECK(covered == keys);

    const QRectF window(0, 0, r.view.width(), r.view.height());
    CHECK(window.contains(rect_in(r.root, plate)));
    std::size_t cells = 0;
    for (int s = 0; s < 14; ++s) {
        open_stage(r, plate, s);
        CHECK(plate->property("chosen").toInt() == s);
        QQuickItem* panel = find(plate, "m2Stage");
        CHECK(text(plate, "m2StageTitle").startsWith(QString::number(s + 1)));
        char prefix[8];
        std::snprintf(prefix, sizeof prefix, "s%02d_", s + 1);
        const QRectF whole = rect_in(r.root, panel);
        for (const std::string& key : mastering2_keys()) {
            const bool own = key.rfind(prefix, 0) == 0 && key != std::string(prefix) + "on" && key != std::string(prefix) + "manual";
            const bool output = s == 13 && (key == "target_lufs" || key == "ceiling_dbtp" || key == "dither");
            if (!own && !output) continue;
            QQuickItem* cell = find(panel, "m2Cell_" + key);
            if (cell == nullptr || !cell->isVisible()) std::fprintf(stderr, "stage %d has no control for %s\n", s + 1, key.c_str());
            CHECK(cell != nullptr && cell->isVisible());
            CHECK(whole.contains(rect_in(r.root, cell)));
            ++cells;
        }
        if (overlapping_words(r.root, plate, "mastering2") != 0) return 1;
    }
    // 9 of the console, 28 on the tiles, the rest in the panels.
    CHECK(cells + 9 + 28 == mastering2_keys().size());
    open_stage(r, plate, 13);
    CHECK(text(plate, "m2Value_target_lufs").endsWith(k(" LUFS")) && text(plate, "m2Value_ceiling_dbtp").endsWith(k(" dBTP")));
    return 0;
}

int by_hand(ClarityRig& r, QQuickItem* plate) {
    open_stage(r, plate, 4);
    CHECK(step(r, "s05_manual") == 0);
    const double was = position(r, "s05_hit");
    drag_up(r, find(plate, "faceKnob_s05_hit"), 40);
    CHECK(position(r, "s05_hit") > was + 0.05);
    CHECK(step(r, "s05_manual") == 1);
    // Given back to Master with the tile's A/M.
    click_at(r, centre(find(plate, "m2Button_s05_manual")));
    CHECK(step(r, "s05_manual") == 0);
    // The stage's switch is a decision of the operator's too.
    CHECK(step(r, "s07_on") == 0 && step(r, "s07_manual") == 0);
    click_at(r, centre(find(plate, "m2Button_s07_on")));
    CHECK(step(r, "s07_on") == 1 && step(r, "s07_manual") == 1);
    // Taste belongs to no stage; a value from elsewhere is not a hand.
    drag_up(r, find(plate, "faceKnob_m_loud"), 40);
    CHECK(position(r, "m_loud") > 0.55 && step(r, "s13_manual") == 0);
    r.inserts.paramStep(k("s09_on"), 1);
    r.settle();
    CHECK(step(r, "s09_on") == 1 && step(r, "s09_manual") == 0);
    // Choices step with their arrows.
    QQuickItem* check = find(plate, "m2Choice_check");
    click_at(r, check->mapToScene(QPointF(check->width() - 5, check->height() / 2)).toPoint());
    CHECK(step(r, "check") == 1 && text(plate, "m2ChoiceText_check") == k("mono"));
    return 0;
}

int readings(ClarityRig& r, QQuickItem* plate) {
    CHECK(text(plate, "m2Read_lufs_i") == k("--") && text(plate, "m2TileLevel_12") == k("--"));
    api::PluginTelemetry t;
    t.insert = r.inserts.controller().slot(0, 0).insert;
    t.sequence = 1;
    t.meter_mask = 0xFF;
    t.meters = {2.5f, -14.0f, -10.0f, -13.8f, -12.1f, -1.0f, -0.2f, 2.0f};
    t.curves = {std::vector<float>(14, 0.0f), std::vector<float>(14, 0.0f), std::vector<float>(14, -14.0f),
                std::vector<float>(8, 0.0f)};
    t.curves[1][12] = 2.5f;  // the limiter reduces
    t.curves[3][2] = -3.0f;  // the low end is held at its third band
    r.inserts.onTelemetry(t);
    r.polish();
    CHECK(text(plate, "m2Read_lufs_i") == k("-13.8") && text(plate, "m2Read_true_peak") == k("-1.0"));
    CHECK(text(plate, "m2Read_gr") == k("2.5") && text(plate, "m2Read_to_target") == k("-0.2"));
    CHECK(text(plate, "m2TileLevel_12") == k("-2.5"));
    CHECK(text(plate, "m2TileLevel_3") == k("off"));  // out of circuit: no figure
    CHECK(find(plate, "m2LowBand_2")->height() > 20.0 && find(plate, "m2LowBand_3")->height() <= 1.0);
    open_stage(r, plate, 1);
    CHECK(text(plate, "m2StageFound").contains(k("clipped")));
    return overlapping_words(r.root, plate, "mastering2 with readings") == 0 ? 0 : 1;
}

int panel() {
    ClarityRig r(1, {facecat::mastering2()});
#ifdef SONORA_UI_MASTER_CONSOLE
    MasterConsoleController::Hooks hooks;
    hooks.timer = false;
    MasterConsoleController master(r.inserts.controller(), hooks);
    r.view.rootContext()->setContextProperty(k("masterConsole"), &master);
#endif
    CHECK(r.open("mix", 1280, 720));
    r.show_panel(0);
    CHECK(r.inserts.panelFaceplate() == k("mastering2"));
    QQuickItem* plate = find(r.root, "faceplate_mastering2");
    CHECK(plate != nullptr && plate->isVisible() && plate->width() == 900);
#ifdef SONORA_UI_MASTER_CONSOLE
    // On a track there is no whole mix to measure: the button is off and says why.
    CHECK(!find(plate, "m2Master")->isEnabled());
    CHECK(text(plate, "m2Status").contains(k("Master strip")));
#endif
    return stages(r, plate) || by_hand(r, plate) || readings(r, plate);
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    sonora::ui::register_types();
    if (choosing() || panel()) return 1;
    std::printf("mastering2_panel: ok\n");
    return 0;
}
