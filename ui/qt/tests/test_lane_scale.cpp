// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0364 §1-2: the lane scale's mapping, pixels, gridlines, snap, zoom and
// fit. No Qt, no model session.
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

#include "automation_edit.h"
#include "lane_scale.h"

using namespace sonora;
using namespace sonora::ui;
using model::AutomationParam;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)
static bool near(float a, float b, float e = 1e-4f) { return std::fabs(a - b) <= e; }

static const float kInf = std::numeric_limits<float>::infinity();
static const float kNan = std::numeric_limits<float>::quiet_NaN();

static void mapping() {
    const LaneScale s = LaneScale::opened(AutomationParam::Volume, -2.4f);
    CHECK(s.span == LaneSpan::Db6);
    CHECK(near(s.centre, -2.0f));  // rounded to 1 dB
    CHECK(near(s.position(-2.0f), 0.5f));
    CHECK(near(s.position(-8.0f), 0.0f));  // bottom edge
    CHECK(near(s.position(4.0f), 1.0f));   // top edge
    CHECK(near(s.position(1.0f), 0.75f));
    CHECK(s.position(-20.0f) == 0.0f && s.position(30.0f) == 1.0f);  // pinned
    CHECK(s.outside(-8.1f) == -1 && s.outside(4.1f) == 1 && s.outside(-8.0f) == 0 && s.outside(4.0f) == 0);
    CHECK(s.position(-kInf) == 0.0f);
    CHECK(s.outside(-kInf) == -1);
    CHECK(s.position(kNan) == 0.0f);
    for (float v = -8.0f; v <= 4.0f; v += 0.5f) CHECK(near(s.value(s.position(v)), v));
    CHECK(near(s.value(-1.0f), -8.0f) && near(s.value(2.0f), 4.0f));  // position clamped
    // a window smaller than the value: the value is out, the centre is not moved
    LaneScale small = s;
    small.span = LaneSpan::Db3;
    CHECK(near(small.position(-2.0f), 0.5f) && small.outside(2.0f) == 1 && small.outside(1.0f) == 0);
    CHECK(near(small.half_span(), 3.0f));
}

static void rounding_and_range() {
    CHECK(near(LaneScale::opened(AutomationParam::Volume, 0.5f).centre, 1.0f));  // ties away
    CHECK(near(LaneScale::opened(AutomationParam::Volume, -0.5f).centre, -1.0f));
    CHECK(near(LaneScale::opened(AutomationParam::Volume, -kInf).centre, 0.0f));
    CHECK(near(LaneScale::opened(AutomationParam::Volume, kNan).centre, 0.0f));
    CHECK(near(LaneScale::opened(AutomationParam::Volume, 99.0f).centre, model::kMaxGainDb));
    CHECK(near(LaneScale::opened(AutomationParam::VolumeTrim, -80.0f).centre, model::kMinTrimDb));
    // +12 in a +-6 window around +10
    const LaneScale hi = LaneScale::opened(AutomationParam::Volume, 10.0f);
    CHECK(near(hi.position(12.0f), 0.5f + 2.0f / 12.0f));
    CHECK(near(hi.value(1.0f), 16.0f));
    // the top of the contract's range clamps the value
    const LaneScale top = LaneScale::opened(AutomationParam::Volume, 24.0f);
    CHECK(near(top.value(1.0f), model::kMaxGainDb));
    CHECK(top.outside(31.0f) == 1 && top.outside(24.0f) == 0);
    const LaneScale trim = LaneScale::opened(AutomationParam::VolumeTrim, 12.0f);
    CHECK(near(trim.value(1.0f), model::kMaxTrimDb));
}

static void full_is_the_taper() {
    LaneScale f = LaneScale::opened(AutomationParam::Volume, 3.0f);
    f.span = LaneSpan::Full;
    for (float v : {-144.0f, -60.0f, -12.0f, 0.0f, 6.0f, 24.0f}) {
        CHECK(f.position(v) == lane_position(AutomationParam::Volume, v));
    }
    for (float p : {0.0f, 0.3f, 0.75f, 1.0f}) CHECK(f.value(p) == lane_value(AutomationParam::Volume, p));
    CHECK(f.outside(-100.0f) == 0);
    CHECK(f.gridlines(400.0f).empty());
    CHECK(f.snap(-2.37f, false) == -2.37f);
    CHECK(f.position(-kInf) == 0.0f);
    // a lane the windows do not cover stays Full
    const LaneScale m = LaneScale::opened(AutomationParam::Mute, 0.0f);
    CHECK(m.span == LaneSpan::Full && m.zoomed_in().span == LaneSpan::Full);
    CHECK(m.position(1.0f) == lane_position(AutomationParam::Mute, 1.0f));
}

static void pixels() {
    const LaneScale s = LaneScale::opened(AutomationParam::Volume, 0.0f);
    CHECK(near(s.pixel_of(0.0f, 120.0f), 60.0f));
    CHECK(near(s.pixel_of(6.0f, 120.0f), 0.0f));  // top is y = 0
    CHECK(near(s.pixel_of(-6.0f, 120.0f), 120.0f));
    CHECK(near(s.pixel_of(-40.0f, 120.0f), 120.0f));
    CHECK(near(s.value_at_pixel(30.0f, 120.0f), 3.0f));
    CHECK(near(s.value_at_pixel(-50.0f, 120.0f), 6.0f));  // above the lane: the window's edge
    CHECK(near(s.value_at_pixel(500.0f, 120.0f), -6.0f));
    for (float v = -6.0f; v <= 6.0f; v += 0.25f) {
        CHECK(near(s.value_at_pixel(s.pixel_of(v, 240.0f), 240.0f), v, 1e-3f));
    }
    CHECK(near(s.value_at_pixel(10.0f, 0.0f), 0.0f));  // a degenerate lane does not divide by zero
}

static void grid() {
    LaneScale s = LaneScale::opened(AutomationParam::Volume, 0.0f);
    // +-6 in 240 px: 1 dB = 20 px, a line each dB, labels each 3 dB
    auto g = s.gridlines(240.0f);
    CHECK(g.size() == 13);
    CHECK(near(g.front().value, -6.0f) && near(g.back().value, 6.0f));
    CHECK(near(g[6].value, 0.0f) && g[6].major && near(g[6].position, 0.5f));
    CHECK(!g[1].major && !g[2].major && g[3].major);  // -3 is major
    // 72 px: 1 dB = 6 px, exactly the minimum
    CHECK(s.gridlines(72.0f).size() == 13);
    // 71 px: 1 dB would be 5.9 px, so 3 dB steps, all labelled
    g = s.gridlines(71.0f);
    CHECK(g.size() == 5 && near(g[1].value, -3.0f) && g[1].major && g[2].major);
    // 24 px: 3 dB = 6 px, still 3 dB
    CHECK(s.gridlines(24.0f).size() == 5);
    // 23 px: 3 dB = 5.75 px, so 6 dB (11.5 px)
    g = s.gridlines(23.0f);
    CHECK(g.size() == 3 && near(g[0].value, -6.0f) && near(g[2].value, 6.0f));
    // 11 px: even 6 dB is 5.5 px, none at all
    CHECK(s.gridlines(11.0f).empty());
    CHECK(s.gridlines(0.0f).empty() && s.gridlines(-5.0f).empty());
    // lines sit on whole dB when the centre does
    s.centre = -2.0f;
    g = s.gridlines(240.0f);
    CHECK(g.size() == 13 && near(g.front().value, -8.0f) && near(g.back().value, 4.0f));
    CHECK(g[2].major && near(g[2].value, -6.0f));
    // a wider window needs wider steps in the same height: 48 dB, 5 px a dB
    s.span = LaneSpan::Db24;
    g = s.gridlines(240.0f);
    CHECK(near(g[1].value - g[0].value, 3.0f));
    s.span = LaneSpan::Db12;
    g = s.gridlines(240.0f);  // 10 px a dB
    CHECK(near(g[1].value - g[0].value, 1.0f));
    // a centre off a step still lines up on whole steps
    s.span = LaneSpan::Db3;
    s.centre = 0.5f;
    g = s.gridlines(240.0f);
    CHECK(g.size() == 6 && near(g.front().value, -2.0f) && near(g.back().value, 3.0f));
    // pan
    LaneScale pan = LaneScale::opened(AutomationParam::Pan, 0.0f);
    CHECK(pan.gridlines(100.0f).empty());  // the whole range: nothing to scale
    pan.span = LaneSpan::Pan50;
    g = pan.gridlines(200.0f);
    CHECK(!g.empty() && near(g[g.size() / 2].value, 0.0f) && g[g.size() / 2].major);
}

static void snapping() {
    LaneScale s = LaneScale::opened(AutomationParam::Volume, 0.0f);
    CHECK(near(s.snap(-7.4f, false), -7.5f));
    CHECK(near(s.snap(-7.25f, false), -7.5f));
    CHECK(near(s.snap(2.2f, false), 2.0f));
    CHECK(s.snap(-2.37f, true) == -2.37f);  // Ctrl: free
    s.span = LaneSpan::Db3;
    CHECK(near(s.snap(1.3f, false), 1.5f));
    s.span = LaneSpan::Db12;
    CHECK(near(s.snap(-7.4f, false), -7.0f));
    CHECK(near(s.snap(-7.5f, false), -8.0f));
    s.span = LaneSpan::Db24;
    CHECK(near(s.snap(10.6f, false), 11.0f));
    CHECK(s.snap(-kInf, false) == -kInf);
    CHECK(near(s.snap(100.0f, false), model::kMaxGainDb));  // snapped, then kept in range
    LaneScale pan = LaneScale::opened(AutomationParam::Pan, 0.0f);
    pan.span = LaneSpan::Pan25;
    CHECK(near(pan.snap(0.123f, false), 0.12f) && near(pan.snap(0.123f, true), 0.123f));
    pan.span = LaneSpan::Pan100;  // the whole range still snaps to 1 %
    CHECK(near(pan.snap(0.123f, false), 0.12f) && pan.snap(0.123f, true) == 0.123f);
}

static void zoom_and_scroll() {
    LaneScale s = LaneScale::opened(AutomationParam::Volume, -3.0f);
    s = s.zoomed_in();
    CHECK(s.span == LaneSpan::Db3 && near(s.centre, -3.0f));
    CHECK(s.zoomed_in().span == LaneSpan::Db3);  // the end stays
    s = s.zoomed_out().zoomed_out();
    CHECK(s.span == LaneSpan::Db12);
    s = s.zoomed_out();
    CHECK(s.span == LaneSpan::Db24);
    s = s.zoomed_out();
    CHECK(s.span == LaneSpan::Full && s.zoomed_out().span == LaneSpan::Full);
    CHECK(s.zoomed_in().span == LaneSpan::Db24);
    // from Fit
    const LaneScale f = fit_lane_scale(AutomationParam::Volume, {-20.0f, 0.0f});  // half 11
    CHECK(f.span == LaneSpan::Fit);
    CHECK(f.zoomed_in().span == LaneSpan::Db6 && f.zoomed_out().span == LaneSpan::Db12);
    // scroll
    s = LaneScale::opened(AutomationParam::Volume, 0.0f).scrolled(3);
    CHECK(near(s.centre, 3.0f) && near(s.scrolled(-5).centre, -2.0f));
    CHECK(near(LaneScale::opened(AutomationParam::Volume, 24.0f).scrolled(5).centre, 24.0f));
    LaneScale full = s;
    full.span = LaneSpan::Full;
    CHECK(near(full.scrolled(2).centre, 3.0f));
    // pan
    LaneScale pan = LaneScale::opened(AutomationParam::Pan, 0.0f);
    CHECK(pan.span == LaneSpan::Pan100);
    pan = pan.zoomed_in();
    CHECK(pan.span == LaneSpan::Pan50);
    pan = pan.scrolled(4);
    CHECK(near(pan.centre, 0.2f));
    pan = pan.zoomed_in();
    CHECK(pan.span == LaneSpan::Pan25);
    pan = pan.zoomed_out().zoomed_out();
    CHECK(pan.span == LaneSpan::Pan100 && near(pan.centre, 0.0f));
    CHECK(near(pan.position(0.5f), lane_position(AutomationParam::Pan, 0.5f)));
}

static void fitting() {
    LaneScale f = fit_lane_scale(AutomationParam::Volume, {-10.0f, -2.0f, -kInf, kNan});
    CHECK(near(f.centre, -6.0f) && near(f.half_span(), 5.0f, 1e-3f));  // 4 dB half-spread + 1 dB
    CHECK(f.outside(-10.0f) == 0 && f.outside(-2.0f) == 0);
    // one point (or all equal): at least +-1 dB
    f = fit_lane_scale(AutomationParam::Volume, {-3.0f});
    CHECK(near(f.centre, -3.0f) && near(f.half_span(), 1.0f));
    // nothing usable: the default window around 0
    f = fit_lane_scale(AutomationParam::Volume, {});
    CHECK(f.span == LaneSpan::Db6 && near(f.centre, 0.0f));
    f = fit_lane_scale(AutomationParam::Volume, {-kInf});
    CHECK(f.span == LaneSpan::Db6);
    // never wider than the range
    f = fit_lane_scale(AutomationParam::VolumeTrim, {-60.0f, 12.0f});
    CHECK(f.half_span() <= (model::kMaxTrimDb - model::kMinTrimDb) / 2.0f + 1e-3f);
    f = fit_lane_scale(AutomationParam::Pan, {-0.2f, 0.2f});
    CHECK(near(f.half_span(), 0.25f, 1e-3f));
    // the fader's silence floor is not a value to fit to or centre on
    f = fit_lane_scale(AutomationParam::Volume, {-144.0f, -10.0f, -2.0f});
    CHECK(near(f.centre, -6.0f) && near(f.half_span(), 5.0f, 1e-3f));
    CHECK(f.outside(-144.0f) == -1);
    f = fit_lane_scale(AutomationParam::Volume, {-144.0f});
    CHECK(f.span == LaneSpan::Db6 && near(f.centre, 0.0f));
    CHECK(near(LaneScale::opened(AutomationParam::Volume, -144.0f).centre, 0.0f));
}

static void header_and_hits() {
    LaneScale s = LaneScale::opened(AutomationParam::Volume, 0.0f);
    CHECK(lane_span_label(s) == "\xC2\xB1" "6 dB");
    s.span = LaneSpan::Full;
    CHECK(lane_span_label(s) == "Full");
    for (const LaneSpan span : {LaneSpan::Db3, LaneSpan::Db6, LaneSpan::Db12, LaneSpan::Db24,
                                LaneSpan::Fit, LaneSpan::Full, LaneSpan::Pan25, LaneSpan::Pan50,
                                LaneSpan::Pan100}) {
        LaneSpan back = LaneSpan::Db3;
        CHECK(lane_span_from_key(lane_span_key(span), back) && back == span);
    }
    LaneSpan none = LaneSpan::Db3;
    CHECK(!lane_span_from_key("huge", none));

    // A point outside the window is not taken, one inside is.
    model::AutomationLane lane;
    lane.param = AutomationParam::Volume;
    lane.points = {{1000, 0.0f}, {2000, 9.0f}};
    const LaneScale w = LaneScale::opened(AutomationParam::Volume, 0.0f);
    CHECK(point_near_in_window(&lane, w, 1000, w.position(0.0f), 100.0, 0.1) == 0);
    CHECK(point_near_in_window(&lane, w, 2000, 1.0, 100.0, 0.1) == -1);
    CHECK(point_near_in_window(nullptr, w, 0, 0.5, 100.0, 0.1) == -1);
}

int main() {
    header_and_hits();
    mapping();
    rounding_and_range();
    full_is_the_taper();
    pixels();
    grid();
    snapping();
    zoom_and_scroll();
    fitting();
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
