// SPDX-License-Identifier: GPL-3.0-or-later
//
// test_faceplates: what a dynamic band of the equalizer is doing, on its strip
// (BandDynamicsView): opened on the band that works, its level against the
// threshold, how far it has moved, and a range of 0 said in words.
#include <algorithm>

#include "faceplates_common.h"

namespace faceplates {

namespace {

// The equalizer as its descriptor declares it, as far as this needs: bands in
// the processor's order, the response curve, Bell 3 dynamic by -6 dB.
api::PluginInfo dynamic_eq() {
    api::PluginInfo info = facecat::rack_entry(*rack_of("eq"));
    const char* order[] = {"hpf_", "lpf_", "low_shelf_", "high_shelf_", "bell1_", "bell2_", "bell3_", "bell4_"};
    const auto rank = [&](const api::PluginParam& p) {
        for (int i = 0; i < 8; ++i)
            if (p.key.rfind(order[i], 0) == 0) return i + 1;
        return 0;
    };
    std::stable_sort(info.params.begin(), info.params.end(),
                     [&](const api::PluginParam& a, const api::PluginParam& b) { return rank(a) < rank(b); });
    const auto ends = [](const std::string& s, const std::string& tail) {
        return s.size() >= tail.size() && s.compare(s.size() - tail.size(), tail.size(), tail) == 0;
    };
    for (uint32_t i = 0; i < info.params.size(); ++i) {
        api::PluginParam& p = info.params[i];
        p.index = i;
        if (rank(p) == 0) continue;
        p.curve_source = "response";
        if (ends(p.key, "_on")) p.default_value = 1.0f;
        if (ends(p.key, "_range") || ends(p.key, "_gain")) {
            p.min = -24.0f;
            p.max = 24.0f;
            p.default_value = p.key == "bell3_range" ? -6.0f : 0.0f;
        }
        if (ends(p.key, "_threshold")) {
            p.min = -80.0f;
            p.max = 0.0f;
            p.default_value = -30.0f;
        }
    }
    for (const char* id : {"bell3_dyn", "bell1_level", "bell3_level"}) {
        const bool level = ends(id, "_level");
        api::PluginMeterInfo m =
            facecat::meter(id, id, api::PluginMeterKind::Other, level ? -80.0f : -24.0f, level ? 0.0f : 24.0f);
        m.slot = static_cast<uint32_t>(info.meters.size());
        info.meters.push_back(std::move(m));
    }
    api::PluginCurveInfo c;
    c.id = "response";
    c.name = "Frequency response";
    c.x_unit = "Hz";
    c.y_unit = "dB";
    c.points = 128;
    c.x_log = true;
    c.x_min = 20.0f;
    c.x_max = 20000.0f;
    c.y_min = -24.0f;
    c.y_max = 24.0f;
    info.curves = {c};
    return info;
}

}  // namespace

int band_dynamics() {
    ClarityRig r(1, {dynamic_eq()});
    CHECK(r.open("mix", 1600, 900));
    r.show_panel(0);
    uint32_t sequence = 0;
    const auto publish = [&](float moved, float bell1, float bell3) {
        api::PluginTelemetry t;
        t.insert = r.inserts.controller().slot(0, 0).insert;
        t.sequence = ++sequence;
        t.meter_mask = 0b11111;
        t.meters = {-12.0f, -12.0f, moved, bell1, bell3};
        t.curves = {std::vector<float>(128, 0.0f)};
        r.inserts.onTelemetry(t);
        r.polish();
    };
    publish(-4.5f, -40.0f, -24.0f);
    QQuickItem* strip = named(r.root, k("faceBandStrip"));
    CHECK(strip != nullptr && strip->isVisible());
    // Nobody picked a band: the one that is dynamic is up, not the first.
    CHECK(named(strip, k("faceBandName"))->property("text").toString() == k("BELL 3"));
    QQuickItem* view = named(strip, k("faceBandDynamics"));
    CHECK(view != nullptr && view->isVisible());
    const QRectF at = rect_in(r.root, view), panel_at = rect_in(r.root, strip);
    CHECK(at.left() >= panel_at.left() && at.right() <= panel_at.right() && at.bottom() <= panel_at.bottom());
    CHECK(named(view, k("bandLevelText"))->property("text").toString() == k("-24.0 dB  +6.0 over"));
    CHECK(named(view, k("bandLevelOver"))->width() > 1.0);
    // The red part starts at the threshold's mark.
    CHECK(std::fabs(named(view, k("bandLevelOver"))->x() - named(view, k("bandThresholdMark"))->x()) < 2.0);
    CHECK(named(view, k("bandMovedText"))->property("text").toString() == k("-4.5 of -6.0 dB"));
    CHECK(named(view, k("bandMovedBar"))->width() > 1.0);
    CHECK(named(strip, k("faceBandTabMoved_7"))->isVisible());
    CHECK(!named(strip, k("faceBandTabMoved_5"))->isVisible());
    CHECK(overlapping_words(r.root, strip, "eq dynamics") == 0);

    // Under the threshold nothing is red.
    publish(0.0f, -40.0f, -50.0f);
    CHECK(named(view, k("bandLevelText"))->property("text").toString() == k("-50.0 dB"));
    CHECK(named(view, k("bandLevelOver"))->width() == 0.0);
    CHECK(named(view, k("bandLevelUnder"))->width() > 1.0);

    // A band with a threshold and no range: its level shows, and it says why
    // it does nothing.
    click(r, named(strip, k("faceBandTab_5")));
    CHECK(named(view, k("bandLevelText"))->property("text").toString() == k("-40.0 dB"));
    CHECK(named(view, k("bandMovedText"))->property("text").toString() == k("Range 0: does nothing"));
    CHECK(overlapping_words(r.root, strip, "eq dynamics, range 0") == 0);
    // Turned down past the level, the threshold is passed.
    r.inserts.paramPosition(k("bell1_threshold"), 0.25);  // -60 dB
    r.settle();
    CHECK(named(view, k("bandLevelText"))->property("text").toString() == k("-40.0 dB  +20.0 over"));
    return 0;
}

}  // namespace faceplates
