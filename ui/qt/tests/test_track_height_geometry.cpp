// SPDX-License-Identifier: GPL-3.0-or-later
//
// Track height geometry (ADR-0106, track_row_geometry.h): the six presets
// in order, the limits a row is held to however it got its height, a height
// of the row's own winning over its preset, the nearest preset of a height,
// one step up and down from a preset and from a height of its own, and the
// height at which a number of rows fill the track area.
#include <cmath>
#include <cstdio>
#include <string>

#include "track_row_geometry.h"
#include "track_views.h"

using namespace sonora::ui;

#define CHECK(cond)                                                               \
    do {                                                                          \
        if (!(cond)) {                                                            \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                             \
        }                                                                         \
    } while (0)

static bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }

static int order_and_limits() {
    // Smallest first, each taller than the one before, medium the base row.
    double last = 0.0;
    for (TrackHeight h : kTrackHeights) {
        CHECK(height_scale(h) > last);
        last = height_scale(h);
    }
    CHECK(near(height_scale(TrackHeight::Medium), 1.0));
    CHECK(near(height_scale(TrackHeight::Mini), kMinRowScale));
    CHECK(near(height_scale(TrackHeight::Extreme), kMaxRowScale));
    CHECK(near(clamp_row_scale(0.01), kMinRowScale) && near(clamp_row_scale(99.0), kMaxRowScale));
    CHECK(near(clamp_row_scale(1.3), 1.3));
    return 0;
}

static int own_height_wins() {
    TrackView v;
    CHECK(near(row_scale(v), 1.0));
    v.height = TrackHeight::Large;
    CHECK(near(row_scale(v), height_scale(TrackHeight::Large)));
    v.scale = 2.0;
    CHECK(near(row_scale(v), 2.0));
    // A stored height outside the limits (a file edited by hand) is held to them.
    v.scale = 40.0;
    CHECK(near(row_scale(v), kMaxRowScale));
    v.scale = 0.001;
    CHECK(near(row_scale(v), kMinRowScale));
    return 0;
}

static int nearest() {
    for (TrackHeight h : kTrackHeights) CHECK(nearest_height(height_scale(h)) == h);
    CHECK(nearest_height(0.1) == TrackHeight::Mini);
    CHECK(nearest_height(0.5) == TrackHeight::Small);
    CHECK(nearest_height(1.1) == TrackHeight::Medium);
    CHECK(nearest_height(1.6) == TrackHeight::Large);
    CHECK(nearest_height(3.0) == TrackHeight::Jumbo);
    CHECK(nearest_height(20.0) == TrackHeight::Extreme);
    return 0;
}

static int steps() {
    TrackView v;
    CHECK(step_height(v, 1) == TrackHeight::Large && step_height(v, -1) == TrackHeight::Small);
    v.height = TrackHeight::Mini;
    CHECK(step_height(v, -1) == TrackHeight::Mini && step_height(v, 1) == TrackHeight::Small);
    v.height = TrackHeight::Extreme;
    CHECK(step_height(v, 1) == TrackHeight::Extreme && step_height(v, -1) == TrackHeight::Jumbo);
    // From a height of its own: the next preset in that direction, not a jump of two.
    v = {};
    v.scale = 1.2;
    CHECK(step_height(v, 1) == TrackHeight::Large && step_height(v, -1) == TrackHeight::Medium);
    return 0;
}

static int fit() {
    // 640 px of track area, a 64 px base row: four rows are 2.5 rows tall each.
    CHECK(near(fit_scale(640.0, 64.0, 4), 2.5));
    // Many rows stop at mini, one row at extreme.
    CHECK(near(fit_scale(640.0, 64.0, 200), kMinRowScale));
    CHECK(near(fit_scale(6400.0, 64.0, 1), kMaxRowScale));
    // No rows, no area, no base row: no answer.
    CHECK(fit_scale(640.0, 64.0, 0) == 0.0 && fit_scale(0.0, 64.0, 3) == 0.0 && fit_scale(640.0, 0.0, 3) == 0.0);
    return 0;
}

int main() {
    if (order_and_limits() || own_height_wins() || nearest() || steps() || fit()) return 1;
    std::printf("track height geometry: ok\n");
    return 0;
}
