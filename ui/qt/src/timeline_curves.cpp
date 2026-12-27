// SPDX-License-Identifier: GPL-3.0-or-later
//
// The curves drawn over a region: its fades and its clip gain line.
#include <algorithm>
#include <cmath>

#include "clip_gain_geometry.h"
#include "timeline_scene_draw.h"

namespace sonora::ui::tl {

using namespace model;

// A fade's gain curve over pixels [fx0, fx1), clipped to [cx0, cx1): the
// curve the engine plays (fade_gain), one column a device pixel, as a line
// 1.5 logical pixels thick joined column to column, with `shade` (when
// non-zero) over what the fade takes away above it.
void draw_fade_curve(double fx0, double fx1, bool rising, FadeShape shape, double cx0,
                     double cx1, double wy, double wh, uint32_t line, uint32_t shade,
                     std::vector<SceneRect>& out, double dpr) {
    if (fx1 - fx0 < 1.0 || wh <= 2) return;
    dpr = dpr >= 1.0 ? dpr : 1.0;
    long first = 0;
    int count = 0;
    device_columns(std::max(fx0, cx0), std::min(fx1, cx1), dpr, first, count);
    const double col_w = 1.0 / dpr;
    double prev = -1;
    for (int i = 0; i < count; ++i) {
        const double px = static_cast<double>(first + i) * col_w;
        const double x = (px + 0.5 * col_w - fx0) / (fx1 - fx0);
        const float g = fade_gain(shape, static_cast<float>(rising ? x : 1.0 - x));
        const double yc = wy + (1.0 - g) * wh;
        if (shade != 0) add(out, px, wy, col_w, yc - wy, shade);
        const double from = prev < 0 ? yc : prev;
        add(out, px, std::min(from, yc) - 0.75, col_w, std::max(1.5, std::abs(yc - from) + 1.5),
            line);
        prev = yc;
    }
}

// A clip's level in dB where its source plays frame `src`: its own gain and
// the line on top, linear in amplitude between points as the engine plays it.
double clip_db_at(const Region& r, Frames src) {
    const auto& line = r.gain_line;
    if (line.empty()) return r.gain_db;
    if (src <= line.front().at) return r.gain_db + line.front().db;
    if (src >= line.back().at) return r.gain_db + line.back().db;
    std::size_t hi = 1;
    while (line[hi].at <= src) ++hi;
    const GainPoint& a = line[hi - 1];
    const GainPoint& b = line[hi];
    const double ga = std::pow(10.0, a.db / 20.0), gb = std::pow(10.0, b.db / 20.0);
    const double x = static_cast<double>(src - a.at) / static_cast<double>(b.at - a.at);
    return r.gain_db + 20.0 * std::log10(ga + x * (gb - ga));
}

// The clip gain scale (clip_gain_geometry.h).
namespace {
double gain_y(double db, double wy, double wh) { return ClipGainArea{wy, wh}.y_of(db); }
}  // namespace

// The gain line over pixels [cx0, cx1) of a region drawn from x0, one column a
// device pixel as the fades are, with a handle square on each point. The region's
// frame `src` plays at x0 + (src - offset) / fpp.
void draw_gain_line(const Region& r, Frames offset, double x0, double cx0, double cx1, double wy,
                    double wh, const ViewState& v, uint32_t colour, std::vector<SceneRect>& out) {
    if (wh <= 8) return;
    if (r.gain_line.empty()) {   // level: one rectangle, not one a column
        add(out, cx0, gain_y(r.gain_db, wy, wh) - 0.5, cx1 - cx0, 1.0, colour);
        return;
    }
    const double dpr = device_ratio(v);
    long first = 0;
    int count = 0;
    device_columns(cx0, cx1, dpr, first, count);
    const double col_w = 1.0 / dpr;
    double prev = -1;
    for (int i = 0; i < count; ++i) {
        const double px = static_cast<double>(first + i) * col_w;
        const Frames src = offset + static_cast<Frames>(std::llround((px + 0.5 * col_w - x0) * v.fpp));
        const double yc = gain_y(clip_db_at(r, src), wy, wh);
        const double from = prev < 0 ? yc : prev;
        add(out, px, std::min(from, yc) - 0.5, col_w, std::max(1.0, std::abs(yc - from) + 1.0),
            colour);
        prev = yc;
    }
    for (const GainPoint& p : r.gain_line) {
        const double hx = x0 + static_cast<double>(p.at - offset) / v.fpp;
        if (hx < cx0 || hx > cx1) continue;
        const double hy = gain_y(r.gain_db + p.db, wy, wh);
        add(out, hx - 3, hy - 3, 6, 6, colour);
        add(out, hx - 2, hy - 2, 4, 4, theme::kFadeShade | 0xff000000u);
    }
}

}  // namespace sonora::ui::tl
