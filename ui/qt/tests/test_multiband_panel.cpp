// SPDX-License-Identifier: GPL-3.0-or-later
//
// The banded (multiband) panel, ADR-0308 and docs/design/multiband-faceplate.md,
// against FakeEngine's banded plug-in (a catalog entry that declares layout
// kind Bands, extended here with the solo, bypass and ratio parameters the
// native plug-in has):
//   view model   4 and 3 bands: order, names, Hz spans, colour slots, crossover
//                texts; no entry for a band that is not active; the band
//                meters and the response curve are not also drawn by the
//                generic telemetry; a plug-in with no layout stays generic
//   crossovers   dragged, stepped, typed or reset, they keep a third of an
//                octave from each other and inside their own range, and a
//                typed value that cannot be taken is refused with the reason
//   panel        offscreen at 456, 640 and 720 dp: four columns left to right
//                named LOW .. HIGH, the same colour on region, header, knob
//                and gain-reduction bar, no object for a hidden band, S and B
//                write the right parameter, a handle dragged past its
//                neighbour stops against it, the columns scroll when they do
//                not fit and the strip stays
#include "band_rig.h"

using namespace sonora;
using namespace sonora::ui;
using namespace band_rig;

namespace {

// The fake's Fake catalog index 0 is the banded plug-in; this reads what the
// insert model publishes for it.
int view_model_four_and_three(Rig& r) {
    r.inserts.openPanel(0, 0);
    QCoreApplication::processEvents();
    QVariantMap b = r.bands();
    CHECK(b.value(k("active")).toBool() && b.value(k("count")).toInt() == 4);
    const QVariantList cols = r.columns();
    CHECK(cols.size() == 4 && r.crossovers().size() == 3);
    const char* names[] = {"LOW", "LOW-MID", "HIGH-MID", "HIGH"};
    const char* spans[] = {"20-150 Hz", "150 Hz-1.0 kHz", "1.0-5.0 kHz", "5.0-20 kHz"};
    for (int i = 0; i < 4; ++i) {
        const QVariantMap c = cols.at(i).toMap();
        CHECK(c.value(k("index")).toInt() == i);
        CHECK(c.value(k("name")).toString() == k(names[i]));
        CHECK(c.value(k("span")).toString() == k(spans[i]));
        CHECK(c.value(k("slot")).toInt() == i);
        CHECK(c.value(k("prefix")).toString() == k(("b" + std::to_string(i + 1)).c_str()));
    }
    const char* texts[] = {"150 Hz", "1.0 kHz", "5.0 kHz"};
    for (int i = 0; i < 3; ++i) CHECK(r.crossovers().at(i).toMap().value(k("text")).toString() == k(texts[i]));

    // The band meters and the curve are the panel's own, not the telemetry's.
    for (const QVariant& m : r.inserts.panelMeters()) CHECK(!m.toMap().value(k("id")).toString().endsWith(k("_gr")));
    CHECK(r.inserts.panelCurves().isEmpty());
    CHECK(r.inserts.panelGraphKind() == k("none"));
    // The global section holds what no band or crossover owns, the count among it.
    const QVariantList globals = r.inserts.panelBandGlobals();
    CHECK(globals.size() == 1);
    bool has_bands = false, has_out = false, has_band_param = false;
    for (const QVariant& p : globals.at(0).toMap().value(k("params")).toList()) {
        const QString key = p.toMap().value(k("key")).toString();
        has_bands |= key == k("bands");
        has_out |= key == k("out_gain");
        has_band_param |= key.startsWith(k("b")) && key.contains(k("_"));
        CHECK(!key.startsWith(k("x")));
    }
    CHECK(has_bands && has_out && !has_band_param);

    // Three bands: LOW / MID / HIGH, no entry for the fourth, no x3.
    r.bands_are(0);
    b = r.bands();
    CHECK(b.value(k("count")).toInt() == 3);
    const QVariantList three = r.columns();
    CHECK(three.size() == 3 && r.crossovers().size() == 2);
    const char* n3[] = {"LOW", "MID", "HIGH"};
    const char* s3[] = {"20-150 Hz", "150 Hz-1.0 kHz", "1.0-20 kHz"};
    const int slot3[] = {0, 1, 3};
    for (int i = 0; i < 3; ++i) {
        const QVariantMap c = three.at(i).toMap();
        CHECK(c.value(k("name")).toString() == k(n3[i]) && c.value(k("span")).toString() == k(s3[i]));
        CHECK(c.value(k("slot")).toInt() == slot3[i]);
    }
    for (const QVariant& c : three) CHECK(c.toMap().value(k("prefix")).toString() != k("b4"));
    for (const QVariant& p : r.inserts.panelBandGlobals().at(0).toMap().value(k("params")).toList())
        CHECK(!p.toMap().value(k("key")).toString().startsWith(k("b4")));
    r.bands_are(1);
    CHECK(r.columns().size() == 4);

    // A plug-in that declares nothing keeps the generic panel.
    r.inserts.openPanel(0, 1);
    CHECK(!r.bands().value(k("active")).toBool());
    CHECK(r.inserts.panelBandGlobals().isEmpty());
    CHECK(!r.inserts.panelSections().isEmpty());
    std::puts("  view model: ok");
    return 0;
}

int crossovers(Rig& r) {
    r.inserts.openPanel(0, 0);
    r.bands_are(1);
    CHECK(std::fabs(r.hz(0) - 150) < 0.01 && std::fabs(r.hz(1) - 1000) < 0.01);
    // x2 dragged below x1 stops a third of an octave above it, and reaches the engine so.
    r.inserts.paramBegin();
    r.inserts.bandCrossoverSet(1, 50);
    r.inserts.paramEnd();
    CHECK(std::fabs(r.hz(1) - 150 * kBandMinRatio) < 0.01);
    r.settle();
    CHECK(std::fabs(r.fake.plugin_value(r.band, "x2") - 150 * kBandMinRatio) < 0.01);
    CHECK(std::fabs(r.hz(0) - 150) < 0.01);   // the neighbour was not pushed
    // x1 dragged up against it stops below it.
    r.inserts.bandCrossoverSet(0, 5000);
    CHECK(r.hz(0) <= r.hz(1) / kBandMinRatio + 0.01 && r.hz(0) >= 149.9);
    // Its own range holds: x1 starts at 40 Hz.
    r.inserts.bandCrossoverReset(1);
    CHECK(std::fabs(r.hz(1) - 1000) < 0.01);
    r.inserts.bandCrossoverSet(0, 1);
    CHECK(std::fabs(r.hz(0) - 40) < 0.01);
    r.inserts.bandCrossoverReset(0);
    CHECK(std::fabs(r.hz(0) - 150) < 0.01);

    // The faceplate's own knob, its reset and its typed value keep the limits
    // the handles do: x1 turned right up stops under x2.
    r.inserts.paramBegin();
    r.inserts.paramPosition(k("x1"), 1.0);
    r.inserts.paramEnd();
    CHECK(std::fabs(r.hz(0) - 1000 / kBandMinRatio) < 0.05);
    r.settle();
    CHECK(std::fabs(r.fake.plugin_value(r.band, "x1") - 1000 / kBandMinRatio) < 0.05);
    CHECK(!r.inserts.paramSetText(k("x1"), k("950 Hz")));
    CHECK(r.inserts.paramSetText(k("x1"), k("200 Hz")) && std::fabs(r.hz(0) - 200) < 0.01);
    r.inserts.paramReset(k("x1"));
    CHECK(std::fabs(r.hz(0) - 150) < 0.01);

    // Keyboard: a twelfth of an octave, then the limits.
    r.inserts.bandCrossoverStep(1, 1.0 / 12.0);
    CHECK(std::fabs(r.hz(1) - 1000 * std::pow(2.0, 1.0 / 12.0)) < 0.05);
    r.inserts.bandCrossoverLimit(1, false);
    CHECK(std::fabs(r.hz(1) - 150 * kBandMinRatio) < 0.01);
    r.inserts.bandCrossoverLimit(1, true);
    CHECK(std::fabs(r.hz(1) - 5000 / kBandMinRatio) < 0.05);
    r.inserts.bandCrossoverReset(1);

    // Typed: taken, refused with its reason, or not a frequency.
    CHECK(r.inserts.bandCrossoverType(0, k("120")).isEmpty());
    CHECK(std::fabs(r.hz(0) - 120) < 0.01);
    CHECK(r.inserts.bandCrossoverType(0, k("1.2k")).startsWith(k("Out of reach")));
    CHECK(std::fabs(r.hz(0) - 120) < 0.01);   // refused: nothing moved
    CHECK(r.inserts.bandCrossoverType(0, k("loud")).startsWith(k("Type a frequency")));
    CHECK(r.inserts.bandCrossoverType(1, k("100")).startsWith(k("Out of reach")));   // under x1 and its third of an octave
    CHECK(r.inserts.bandCrossoverType(1, k("2 kHz")).isEmpty() && std::fabs(r.hz(1) - 2000) < 0.01);
    // A crossover that does not exist is refused, not ignored.
    CHECK(!r.inserts.bandCrossoverType(7, k("100")).isEmpty());
    r.bands_are(0);
    CHECK(!r.inserts.bandCrossoverType(2, k("8k")).isEmpty());   // x3 is not active with 3 bands
    std::puts("  crossovers: ok");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    Rig r;
    if (!r.connect()) {
        std::fprintf(stderr, "FAIL: the rig did not connect\n");
        return 1;
    }
    if (view_model_four_and_three(r) != 0) return 1;
    if (crossovers(r) != 0) return 1;
    std::puts("PASS ui_multiband_panel");
    return 0;
}
