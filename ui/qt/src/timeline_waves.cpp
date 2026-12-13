// SPDX-License-Identifier: GPL-3.0-or-later
//
// The waveform overviews: a region's channels and the take being recorded.
#include <algorithm>
#include <cmath>

#include "timeline_scene_draw.h"

namespace sonora::ui::tl {

using namespace model;

// One channel's min/max columns, one a device pixel, centred in [wy, wy + wh).
void draw_wave_lane(const Region& r, std::size_t ch, Frames offset, double x0, double cx0,
                    double cx1, double wy, double wh, const ViewState& v, uint32_t palette,
                    uint8_t alpha, const PeakSource& peaks, Scene& out) {
    const double dpr = device_ratio(v);
    long first = 0;
    int count = 0;
    device_columns(cx0, cx1, dpr, first, count);
    if (count <= 0) return;
    const double col_w = 1.0 / dpr, col_fpp = v.fpp / dpr;
    // Reused across builds: a scroll step allocates nothing once warm.
    static thread_local std::vector<PeakPair> buf;
    buf.resize(static_cast<std::size_t>(count));
    const double src_first = static_cast<double>(offset) + (first * col_w - x0) * v.fpp;
    peaks.peaks(r.channels[ch].source, r.channels[ch].channel,
                static_cast<Frames>(std::llround(src_first)), col_fpp, count, buf.data());
    ++out.stats.peak_calls;
    const double mid = wy + wh / 2, half = wh / 2;
    const uint32_t wave = with_alpha(r.mute ? theme::kTextTertiary : theme::region_wave(palette), alpha);
    // The waveform is drawn at the clip's level, so a boost shows. A level
    // without a line is one gain for every column: computed once.
    const bool line = !r.gain_line.empty();
    const double flat = std::pow(10.0, static_cast<double>(r.gain_db) / 20.0);
    for (int i = 0; i < count; ++i) {
        const double px = static_cast<double>(first + i) * col_w;
        if (px < cx0 - 0.5 * col_w || px >= cx1) continue;
        double lin = flat;
        if (line) {
            const Frames src = offset + static_cast<Frames>(std::llround((px + 0.5 * col_w - x0) * v.fpp));
            lin = std::pow(10.0, clip_db_at(r, src) / 20.0);
        }
        const double top = std::max(wy, mid - std::min(1.0, static_cast<double>(buf[i].max) * v.wave_scale * lin) * half);
        const double bot = std::min(wy + wh, mid - std::max(-1.0, static_cast<double>(buf[i].min) * v.wave_scale * lin) * half);
        add(out.waves, px, top, col_w, std::max(col_w, bot - top), wave);
        ++out.stats.wave_columns;
    }
}

// The take being recorded, one region per recording lane: body, name band
// and overview in the record colour, so it reads as recording and as
// nothing else (ui-design.md, "Colour means something, once").
void draw_live_take(const LiveTake& live, const ViewState& v, std::vector<SceneRect>& out) {
    const uint32_t body = theme::region_body(theme::kRecord);
    const uint32_t band_colour = theme::region_name_band(theme::kRecord);
    const uint32_t wave = theme::region_wave(theme::kRecord);
    static thread_local std::vector<PeakPair> buf;
    ViewState row_view = v;
    for (const LiveTake::Lane& lane : live.lanes()) {
        if (lane.end <= lane.start) continue;
        if (v.row_hidden(lane.row)) continue;
        row_view.track_height = v.row_h(lane.row);
        const ViewState& v = row_view;
        const double lane_y = v.y_of_track(lane.row);
        if (lane_y + v.track_height < 0 || lane_y > v.height) continue;
        const double x0 = v.x_of(lane.start), x1 = v.x_of(lane.end);
        if (x1 < 0 || x0 > v.width) continue;
        // At least a pixel, so the first tick of a take already shows.
        const double cx0 = std::max(0.0, x0), cx1 = std::min(v.width, std::max(x1, x0 + 1));
        const double y = lane_y + kLaneInset;
        const double h = v.track_height - 2 * kLaneInset;
        add(out, cx0, y, cx1 - cx0, h, body);
        const double band = std::min<double>(theme::kRegionNameBand, h / 3);
        add(out, cx0, y, cx1 - cx0, band, band_colour);
        double wy = 0, wh = 0;
        wave_area(lane_y, v, wy, wh);
        const int first_px = static_cast<int>(std::floor(cx0));
        const int count = static_cast<int>(std::ceil(cx1)) - first_px;
        if (count <= 0 || wh <= 2) continue;
        buf.resize(static_cast<std::size_t>(count));
        live.peaks(lane, static_cast<Frames>(std::llround(v.scroll + first_px * v.fpp)), v.fpp,
                   count, buf.data());
        const double mid = wy + wh / 2, half = wh / 2;
        for (int i = 0; i < count; ++i) {
            const double px = first_px + i;
            if (px < cx0 - 0.5 || px >= cx1) continue;
            const double m = std::min(1.0, static_cast<double>(buf[i].max) * v.wave_scale);
            if (m <= 0) continue;
            add(out, px, mid - m * half, 1.0, std::max(1.0, 2 * m * half), wave);
        }
    }
}

}  // namespace sonora::ui::tl
