// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the generic insert panel says about its controls:
//   - four knobs of a section share one row at the panel's usual width (an
//     EQ band's On, Frequency, Gain and Q are not split over two);
//   - a section's heading is its fold control: the whole row takes the
//     click, and folded it says how many controls it hides;
//   - a readout shows a field's edge and says how to type a value while the
//     pointer is over it, and not otherwise;
//   - the header's buttons each say what they do;
//   - the subtitle names the number it ends with: the plug-in's latency.
#include <QGuiApplication>
#include <cmath>
#include <cstdio>

#include "clarity_rig.h"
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

api::PluginInfo band_like() {
    using namespace facecat;
    api::PluginInfo p = entry("x", "Band-like",
                              {toggle("on", "Bell 1", 1.0f, "Bell 1"), knob("freq", "Frequency", 20.0f, 20000.0f, 400.0f, "Hz", "Bell 1"),
                               knob("gain", "Gain", -18.0f, 18.0f, 0.0f, "dB", "Bell 1"),
                               knob("q", "Q", 0.1f, 10.0f, 1.0f, "", "Bell 1"),
                               knob("out", "Output", -12.0f, 12.0f, 0.0f, "dB", "Output")},
                              false);
    p.id = "urn:other:band";
    api::PluginMeterInfo sat = meter("sat", "Saturation", api::PluginMeterKind::Other, 0.0f, 1.0f);
    sat.unit = "";
    sat.slot = static_cast<uint32_t>(p.meters.size());
    p.meters.push_back(sat);
    return p;
}

int panel() {
    ClarityRig r(2, {band_like()});
    CHECK(r.open("mix"));
    // The plug-in reports a latency, as a real one does through the engine.
    r.fake.script_plugin_latency("urn:other:band", 64);
    r.settle();
    r.show_panel(0);

    // Four across: the band's controls on one line.
    const char* row[] = {"param_on", "param_freq", "param_gain", "param_q"};
    QQuickItem* first = named(r.root, k(row[0]));
    CHECK(first != nullptr);
    double last_right = -1;
    for (const char* name : row) {
        QQuickItem* cell = named(r.root, k(name));
        CHECK(cell != nullptr && cell->isVisible());
        const QRectF at = rect_in(r.root, cell);
        CHECK(std::fabs(at.top() - rect_in(r.root, first).top()) < 0.6);
        CHECK(at.left() >= last_right - 0.6 && at.width() >= 64);   // side by side, a knob's width each
        last_right = at.right();
    }

    // The heading folds its group, from anywhere on its row, and says what it hides.
    QQuickItem* heading = named(r.root, k("sectionHeader_Bell 1"));
    QQuickItem* folded = named(r.root, k("sectionFolded_Bell 1"));
    CHECK(heading != nullptr && folded != nullptr && heading->height() >= 24 && !folded->isVisible());
    const QPoint far_right = heading->mapToScene(QPointF(heading->width() - 6, heading->height() / 2)).toPoint();
    QTest::mouseClick(&r.view, Qt::LeftButton, {}, far_right);
    r.polish();
    CHECK(!named(r.root, k("param_freq"))->isVisible());
    CHECK(folded->isVisible() && folded->property("text").toString() == k("4 controls hidden"));
    CHECK(named(r.root, k("param_out"))->isVisible());
    QTest::mouseClick(&r.view, Qt::LeftButton, {}, centre(heading));
    r.polish();
    CHECK(named(r.root, k("param_freq"))->isVisible() && !folded->isVisible());

    // A readout is a field under the pointer, and says so.
    QQuickItem* edge = named(r.root, k("readoutEdge_freq"));
    QQuickItem* tip = named(r.root, k("readoutTip_freq"));
    QQuickItem* area = named(r.root, k("readoutArea_freq"));
    CHECK(edge != nullptr && tip != nullptr && area != nullptr && !edge->isVisible() && !tip->isVisible());
    QTest::mouseMove(&r.view, centre(area) + QPoint(1, 0));
    QTest::mouseMove(&r.view, centre(area));
    QCoreApplication::processEvents();
    CHECK(edge->isVisible() && tip->isVisible());
    CHECK(tip->property("text").toString().contains(k("type a value")));
    QTest::mouseMove(&r.view, centre(heading));
    QCoreApplication::processEvents();
    CHECK(!edge->isVisible() && !tip->isVisible());

    // A meter with a long name of its own is not cut, and the bars line up.
    api::PluginTelemetry t;
    t.insert = r.inserts.controller().slot(0, 0).insert;
    t.sequence = 1;
    t.meter_mask = 0b111;
    t.meters = {-12.0f, -14.0f, 0.4f};
    r.inserts.onTelemetry(t);
    r.polish();
    QQuickItem* long_bar = named(r.root, k("meter_sat"));
    CHECK(long_bar != nullptr && long_bar->isVisible());
    QQuickItem* long_name = named(long_bar, k("meterBarName"));
    CHECK(long_name != nullptr && !long_name->property("truncated").toBool());
    CHECK(long_name->width() >= long_name->property("contentWidth").toDouble() - 0.6);

    // Every header button says what it does.
    for (const char* name : {"insertPanelBypass", "insertPanelCompareA", "insertPanelCompareB", "insertPanelActive",
                             "insertPanelRemove"}) {
        QQuickItem* b = named(r.root, k(name));
        CHECK(b != nullptr && !b->property("tip").toString().isEmpty());
    }
    // The number at the end of the subtitle is named.
    CHECK(r.inserts.panelSubtitle().contains(k("latency 64 samples")));
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    sonora::ui::register_types();
    if (panel()) return 1;
    std::printf("insert panel clarity: ok\n");
    return 0;
}
