// SPDX-License-Identifier: GPL-3.0-or-later
//
// The drawing pieces the timeline scene's files share (timeline_scene.cpp,
// timeline_waves.cpp, timeline_curves.cpp, timeline_rulers.cpp). Internal to
// those files: nothing else includes it.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "clip_gain_geometry.h"
#include "theme.h"
#include "timeline_scene.h"

namespace sonora::ui::tl {

constexpr float kLaneInset = 2.0f;  // between a region and its lane's edges

inline void add(std::vector<SceneRect>& out, double x, double y, double w, double h, uint32_t argb) {
    if (w <= 0 || h <= 0) return;
    out.push_back({static_cast<float>(x), static_cast<float>(y), static_cast<float>(w),
                   static_cast<float>(h), argb});
}

inline void outline(std::vector<SceneRect>& out, double x, double y, double w, double h, double t,
             uint32_t argb) {
    add(out, x, y, w, t, argb);
    add(out, x, y + h - t, w, t, argb);
    add(out, x, y, t, h, argb);
    add(out, x + w - t, y, t, h, argb);
}

inline uint32_t with_alpha(uint32_t argb, uint8_t a) { return (argb & 0x00ffffffu) | (uint32_t(a) << 24); }

// The area a region's waveform is drawn in, under its name band.
inline void wave_area(double lane_y, const ViewState& v, double& wy, double& wh) {
    const double y = lane_y + kLaneInset;
    const double h = v.track_height - 2 * kLaneInset;
    const double band = std::min<double>(theme::kRegionNameBand, h / 3);
    wy = y + band + 1;
    wh = h - band - 2;
}

// The device columns covering logical pixels [cx0, cx1) at `dpr`: the first
// column's index and how many. A column is 1/dpr logical pixels wide and
// starts on a device pixel, so a waveform is as fine as the screen.
inline void device_columns(double cx0, double cx1, double dpr, long& first, int& count) {
    first = static_cast<long>(std::floor(cx0 * dpr));
    count = static_cast<int>(static_cast<long>(std::ceil(cx1 * dpr)) - first);
}

inline double device_ratio(const ViewState& v) { return v.dpr >= 1.0 ? v.dpr : 1.0; }

// Runs `draw`, a function that writes a Scene's `rects` and `labels`, so that
// its rectangles land in `out.top` (ADR-0377 §1). Swaps, never copies.
template <typename Draw>
void into_top(Scene& out, Draw&& draw) {
    Scene top;
    top.rects.swap(out.top);
    top.labels.swap(out.labels);
    draw(top);
    top.rects.swap(out.top);
    top.labels.swap(out.labels);
    out.stats.wave_columns += top.stats.wave_columns;
    out.stats.peak_calls += top.stats.peak_calls;
}

// Runs `draw`, a function that draws ONE region into a Scene, so that its
// body, waveform and decor land in `out.top` together, in that order (ADR-0377 §1): a region a drag holds over others must cover their
// waveforms, which the layer order alone (all bodies under all waves) would
// let show through. Only for what is in the hand; a few regions at most.
template <typename Draw>
void lifted(Scene& out, Draw&& draw) {
    static thread_local Scene lift;
    lift.waves.clear();
    lift.top.clear();
    lift.stats = {};
    lift.rects.swap(out.top);
    lift.labels.swap(out.labels);
    draw(lift);
    lift.rects.insert(lift.rects.end(), lift.waves.begin(), lift.waves.end());
    lift.rects.insert(lift.rects.end(), lift.top.begin(), lift.top.end());
    lift.rects.swap(out.top);
    lift.labels.swap(out.labels);
    out.stats.wave_columns += lift.stats.wave_columns;
    out.stats.peak_calls += lift.stats.peak_calls;
}

// What a waveform is drawn from, and whether this build draws waveforms at
// all (false: the last build's `waves` stand).
struct WaveInput {
    const PeakSource& peaks;
    bool waves = true;
};

// timeline_curves.cpp
void draw_fade_curve(double fx0, double fx1, bool rising, model::FadeShape shape, double cx0,
                     double cx1, double wy, double wh, uint32_t line, uint32_t shade,
                     std::vector<SceneRect>& out, double dpr = 1.0);
double clip_db_at(const model::Region& r, model::Frames src);
void draw_gain_line(const model::Region& r, model::Frames offset, double x0, double cx0,
                    double cx1, double wy, double wh, const ViewState& v, uint32_t colour,
                    std::vector<SceneRect>& out);

// timeline_scene_gain.cpp: the line's value at the clip's left end, and the
// line where a drag would leave it, with the value beside the pointer.
void draw_gain_value(const model::Region& r, model::Frames offset, double x0, double cx0,
                     double cx1, const ClipGainArea& area, const ViewState& v,
                     std::vector<SceneLabel>& out);
void draw_gain_drag(const model::Snapshot& s, const ViewState& v, const Selection& sel,
                    const Drag& drag, Scene& out);

// timeline_waves.cpp
void draw_wave_lane(const model::Region& r, std::size_t ch, model::Frames offset, double x0,
                    double cx0, double cx1, double wy, double wh, const ViewState& v,
                    uint32_t palette, uint8_t alpha, const PeakSource& peaks, Scene& out);
void draw_live_take(const LiveTake& live, const ViewState& v, std::vector<SceneRect>& out);

}  // namespace sonora::ui::tl
