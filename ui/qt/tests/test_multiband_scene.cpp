// SPDX-License-Identifier: GPL-3.0-or-later
//
// The banded (multiband) panel drawn offscreen (ADR-0308, docs/design/
// multiband-faceplate.md), at 456, 640 and 720 dp: four columns left to right
// named LOW .. HIGH, the same colour on region, header, knob and gain-
// reduction bar, no object for a hidden band, S and B write the right
// parameter, a handle dragged past its neighbour stops against it, a typed
// frequency out of reach stays open with the reason, the columns scroll when
// they do not fit and the strip stays, and a plug-in with no layout keeps the
// generic panel.
#include "band_rig.h"

using namespace sonora;
using namespace sonora::ui;
using namespace band_rig;

namespace {

int panel(PanelScene& s, int width, int expected_bands) {
    const std::string label = "width " + std::to_string(width) + ", " + std::to_string(expected_bands) + " bands";
    s.r.inserts.openPanel(0, 0);
    s.r.bands_are(expected_bands == 4 ? 1 : 0);
    s.show_panel(0, width);
    QQuickItem* root = s.root;
    QQuickItem* loader = named(root, k("insertBandPanel"));
    CHECK_AT(loader != nullptr && loader->isVisible(), label);

    // One column per active band, left to right in frequency order, and none for a hidden one.
    CHECK_AT(count_named(root, "bandColumn_") == expected_bands, label);
    CHECK_AT(count_named(root, "bandRegion_") == expected_bands, label);
    CHECK_AT(count_named(root, "bandHandle_") == expected_bands - 1, label);
    CHECK_AT(named(root, k("bandColumn_" + QString::number(expected_bands))) == nullptr, label);
    CHECK_AT(named(root, k("bandHandle_" + QString::number(expected_bands - 1))) == nullptr, label);
    const QVariantList cols = s.r.columns();
    double last_x = -1;
    for (int i = 0; i < expected_bands; ++i) {
        QQuickItem* column = named(root, nm("bandColumn_", i));
        QQuickItem* name = named(root, nm("bandName_", i));
        QQuickItem* span = named(root, nm("bandSpan_", i));
        CHECK_AT(column != nullptr && name != nullptr && span != nullptr, label);
        const QVariantMap c = cols.at(i).toMap();
        CHECK_AT(name->property("text").toString() == c.value(k("name")).toString(), label);
        CHECK_AT(span->property("text").toString() == c.value(k("span")).toString(), label);
        const double x = column->mapToItem(root, QPointF(0, 0)).x();
        CHECK_AT(x > last_x, label);
        last_x = x;
        // The same hue on the region, the header and the knob accent.
        const QColor hue = band_colour(c.value(k("slot")).toInt());
        QQuickItem* region = named(root, nm("bandRegion_", i));
        QQuickItem* fill = region->childItems().at(0);
        CHECK_AT(rgb_of(fill) == hue && std::fabs(fill->property("color").value<QColor>().alphaF() - theme::kBandFillAlpha) < 0.01,
                 label);
        CHECK_AT(rgb_of(named(root, nm("bandHeader_", i))) == hue, label);
        std::vector<QQuickItem*> knobs;
        collect(column, nm("bandKnob_", i) + k("_"), knobs);
        CHECK_AT(!knobs.empty(), label);
        CHECK_AT(rgb_of(knobs.front(), "accent") == hue, label);
    }
    // The bypassed or hidden band has nothing in the global row: Output is there.
    CHECK_AT(named(root, k("param_out_gain")) != nullptr, label);
    CHECK_AT(named(root, k("param_b1_thr")) == nullptr && named(root, k("param_x1")) == nullptr, label);

    // Fit: 640 and 720 hold the columns; the default width scrolls them and the strip stays.
    QQuickItem* flick = named(root, k("bandColumns"));
    QQuickItem* strip = named(root, k("bandStrip"));
    CHECK_AT(flick != nullptr && strip != nullptr, label);
    const double need = flick->property("contentWidth").toDouble();
    const bool scrolls = need > flick->width() + 0.5;
    const double min_need = expected_bands * theme::kBandColumnMin + 8.0 * (expected_bands - 1);
    CHECK_AT(scrolls == (min_need > flick->width() + 0.5), label);
    if (width >= 640) CHECK_AT(!scrolls, label);
    if (scrolls) {
        CHECK_AT(named(root, k("bandScrollBar"))->isVisible(), label);
        for (QQuickItem* p = strip->parentItem(); p != nullptr; p = p->parentItem()) CHECK_AT(p != flick, label);   // the strip stays
    } else {
        QQuickItem* last = named(root, nm("bandColumn_", expected_bands - 1));
        CHECK_AT(rect_in(root, last).right() <= rect_in(root, flick).right() + 0.5, label);
    }
    QQuickItem* column0 = named(root, k("bandColumn_0"));
    CHECK_AT(column0->width() >= theme::kBandColumnMin - 0.5 && column0->width() <= theme::kBandColumnMax + 0.5, label);
    return 0;
}

int panel_all(PanelScene& s) {
    for (int w : {456, 640, 720}) {
        if (panel(s, w, 4) != 0 || panel(s, w, 3) != 0) return 1;
    }
    std::puts("  panel: ok");
    return 0;
}

int solo_bypass_and_gain_reduction(PanelScene& s) {
    s.r.inserts.openPanel(0, 0);
    s.r.bands_are(1);
    s.show_panel(0, 720);
    QQuickItem* root = s.root;
    QQuickItem* solo = named(root, k("bandSolo_1"));
    QQuickItem* byp = named(root, k("bandBypass_2"));
    CHECK(solo != nullptr && solo->isVisible() && byp != nullptr && byp->isVisible());
    CHECK(s.r.fake.plugin_value(s.r.band, "b2_solo") == 0.0f);
    QTest::mouseClick(&s.view, Qt::LeftButton, Qt::NoModifier, centre(solo));
    s.polish();
    // Solo on band 2 is b2_solo and nothing else; the column shows it.
    CHECK(s.r.fake.plugin_value(s.r.band, "b2_solo") == 1.0f);
    CHECK(s.r.fake.plugin_value(s.r.band, "b1_solo") == 0.0f && s.r.fake.plugin_value(s.r.band, "b3_solo") == 0.0f);
    CHECK(s.r.columns().at(1).toMap().value(k("solo")).toMap().value(k("on")).toBool());
    CHECK(solo->property("active").toBool());
    // The others' headers dim to the band colour at the dim alpha.
    QQuickItem* h0 = named(root, k("bandHeader_0"));
    CHECK(std::fabs(h0->property("color").value<QColor>().alphaF() - theme::kBandDimAlpha) < 0.01);
    QQuickItem* h1 = named(root, k("bandHeader_1"));
    CHECK(h1->property("color").value<QColor>().alpha() == 255);
    QTest::mouseClick(&s.view, Qt::LeftButton, Qt::NoModifier, centre(solo));
    s.polish();
    CHECK(s.r.fake.plugin_value(s.r.band, "b2_solo") == 0.0f);

    // Bypass on band 3 greys its own header and writes b3_bypass.
    QTest::mouseClick(&s.view, Qt::LeftButton, Qt::NoModifier, centre(byp));
    s.polish();
    CHECK(s.r.fake.plugin_value(s.r.band, "b3_bypass") == 1.0f && s.r.fake.plugin_value(s.r.band, "b2_bypass") == 0.0f);
    CHECK(named(root, k("bandHeader_2"))->property("color").value<QColor>() == QColor::fromRgba(theme::kRaised));
    QTest::mouseClick(&s.view, Qt::LeftButton, Qt::NoModifier, centre(byp));
    s.polish();

    // Gain reduction: the bar, its value, in the band's colour; band 4 is 0.
    CHECK(named(root, k("bandGrText_0"))->property("text").toString() == k("--"));   // no frame yet: no bar, no zero
    s.gain_reduction(6.0f, 0.0f, 12.0f, 30.0f);
    CHECK(named(root, k("bandGrText_0"))->property("text").toString() == k("-6.0 dB"));
    CHECK(named(root, k("bandGrText_1"))->property("text").toString() == k("0.0 dB"));
    CHECK(named(root, k("bandGrText_2"))->property("text").toString() == k("-12.0 dB"));
    std::vector<QQuickItem*> fills;
    collect(root, k("bandGrFill"), fills);
    CHECK(fills.size() == 4);
    CHECK(std::fabs(fills[0]->height() - (6.0 / 24.0 * theme::kBandGrHeight - 2)) < 1.0);
    CHECK(fills[1]->height() < 1.0);
    CHECK(std::fabs(fills[2]->height() - (12.0 / 24.0 * theme::kBandGrHeight - 2)) < 1.0);
    for (int i = 0; i < 4; ++i) CHECK(rgb_of(fills[static_cast<std::size_t>(i)]) == band_colour(i));
    // Past the range the bar clamps.
    CHECK(fills[3]->height() <= theme::kBandGrHeight);
    std::puts("  solo, bypass, gain reduction: ok");
    return 0;
}

int handles(PanelScene& s) {
    s.r.inserts.openPanel(0, 0);
    s.r.bands_are(1);
    s.show_panel(0, 720);
    QQuickItem* root = s.root;
    QQuickItem* h0 = named(root, k("bandHandle_0"));
    QQuickItem* h1 = named(root, k("bandHandle_1"));
    CHECK(h0 != nullptr && h1 != nullptr);
    CHECK(h0->width() >= theme::kBandHandleHit && h0->height() >= theme::kBandStripHeight - 0.5);
    QQuickItem* strip = named(root, k("bandStrip"));
    // A handle sits where its frequency is on the log axis.
    const double w = strip->width();
    CHECK(std::fabs(h0->x() + h0->width() / 2 - w * std::log(150.0 / 20.0) / std::log(1000.0)) < 1.0);

    // Drag x2 far to the left of x1: it stops a third of an octave above it.
    const QPoint from = centre(h1);
    const QPoint to(static_cast<int>(strip->mapToScene(QPointF(h0->x() - 60, 0)).x()), from.y());
    QTest::mousePress(&s.view, Qt::LeftButton, Qt::NoModifier, from);
    QTest::mouseMove(&s.view, QPoint((from.x() + to.x()) / 2, from.y()));
    QTest::mouseMove(&s.view, to);
    s.polish();
    CHECK(std::fabs(s.r.hz(1) - 150 * kBandMinRatio) < 0.5);
    CHECK(std::fabs(s.r.hz(0) - 150) < 0.01);   // x1 was not pushed
    QTest::mouseRelease(&s.view, Qt::LeftButton, Qt::NoModifier, to);
    s.polish();
    CHECK(std::fabs(s.r.fake.plugin_value(s.r.band, "x2") - 150 * kBandMinRatio) < 0.5);
    // The handle sits on the clamped value, not at the pointer.
    CHECK(std::fabs(h1->x() + h1->width() / 2 - w * std::log(s.r.hz(1) / 20.0) / std::log(1000.0)) < 1.0);

    // The keyboard: focus, then Right steps a twelfth of an octave.
    const double before = s.r.hz(1);
    h1->forceActiveFocus();
    QTest::keyClick(&s.view, Qt::Key_Right);
    s.polish();
    CHECK(std::fabs(s.r.hz(1) - before * std::pow(2.0, 1.0 / 12.0)) < 0.5);
    QTest::keyClick(&s.view, Qt::Key_Home);
    CHECK(std::fabs(s.r.hz(1) - 150 * kBandMinRatio) < 0.5);

    // The Hz value is a field: a typed value out of reach stays open with the reason.
    QQuickItem* pill = named(root, k("bandHz_1"));
    QQuickItem* field = named(root, k("bandHzField_1"));
    CHECK(pill != nullptr && field != nullptr && !field->isVisible());
    QTest::mouseClick(&s.view, Qt::LeftButton, Qt::NoModifier, centre(pill));
    s.polish();
    CHECK(field->isVisible());
    field->setProperty("text", k("50"));
    QMetaObject::invokeMethod(field, "accepted");
    s.polish();
    QQuickItem* problem = named(root, k("bandHzProblem_1"));
    CHECK(problem != nullptr && problem->isVisible() && field->isVisible());
    field->setProperty("text", k("2k"));
    QMetaObject::invokeMethod(field, "accepted");
    s.polish();
    CHECK(!field->isVisible() && std::fabs(s.r.hz(1) - 2000) < 0.5);
    std::puts("  handles: ok");
    return 0;
}

int generic_panel_stays(PanelScene& s) {
    s.show_panel(1, 456);
    CHECK(named(s.root, k("insertBandPanel")) == nullptr || !named(s.root, k("insertBandPanel"))->isVisible());
    CHECK(count_named(s.root, "bandColumn_") == 0);
    CHECK(named(s.root, k("param_gain")) != nullptr);
    std::puts("  generic panel: ok");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    PanelScene s;
    if (!s.open()) {
        std::fprintf(stderr, "FAIL: the window did not open\n");
        return 1;
    }
    if (panel_all(s) != 0) return 1;
    if (solo_bypass_and_gain_reduction(s) != 0) return 1;
    if (handles(s) != 0) return 1;
    if (generic_panel_stays(s) != 0) return 1;
    std::puts("PASS ui_multiband_scene");
    return 0;
}
