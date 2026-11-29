// SPDX-License-Identifier: GPL-3.0-or-later
//
// How the Edit view sizes a track's row (ADR-0106): the height preset, or the
// height a drag of the row's lower edge left, scales the base row, and a hidden row is zero tall, so it keeps its index (every
// selection, hit test and command still counts tracks the same way) but takes
// no room and is never drawn or hit. The policy is a seam: the controller
// asks it, the interface's TrackViewModel answers, and a test hands in a fake.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "track_views.h"

namespace sonora::ui {

struct RowSpec {
    double scale = 1.0;  // of the base row height
    bool hidden = false;
    // The row is tall enough that its automation lanes are disclosed with
    // it (jumbo and taller), unless the operator closed them there.
    bool lanes = false;
};

// From this scale a row discloses its automation lanes on its own.
constexpr double kAutoLanesScale = 2.8;

constexpr double height_scale(TrackHeight h) {
    switch (h) {
        case TrackHeight::Mini: return 0.4;
        case TrackHeight::Small: return 0.55;
        case TrackHeight::Medium: return 1.0;
        case TrackHeight::Large: return 1.7;
        case TrackHeight::Jumbo: return 2.8;
        case TrackHeight::Extreme: return 4.5;
    }
    return 1.0;
}

// A row is never smaller than mini nor taller than extreme, however it got
// its height.
constexpr double kMinRowScale = 0.4;
constexpr double kMaxRowScale = 4.5;
inline double clamp_row_scale(double scale) { return std::clamp(scale, kMinRowScale, kMaxRowScale); }

// The scale a view asks for: its own height when a drag left one, else its preset's.
inline double row_scale(const TrackView& v) {
    return v.scale > 0.0 ? clamp_row_scale(v.scale) : height_scale(v.height);
}

// The preset a scale is nearest to, by ratio (the presets are not evenly
// spaced): what the header's content adapts to, and what the list names.
inline TrackHeight nearest_height(double scale) {
    TrackHeight best = TrackHeight::Medium;
    double best_distance = 1e9;
    for (TrackHeight h : kTrackHeights) {
        const double d = std::fabs(std::log(std::max(scale, 1e-6) / height_scale(h)));
        if (d < best_distance) {
            best_distance = d;
            best = h;
        }
    }
    return best;
}

// One preset up (+1) or down (-1) from where a view stands: from a height of
// its own, the next preset in that direction. Stops at mini and at extreme.
inline TrackHeight step_height(const TrackView& v, int direction) {
    const double now = row_scale(v);
    constexpr int n = static_cast<int>(sizeof(kTrackHeights) / sizeof(kTrackHeights[0]));
    if (direction > 0) {
        for (int i = 0; i < n; ++i)
            if (height_scale(kTrackHeights[i]) > now + 1e-9) return kTrackHeights[i];
        return TrackHeight::Extreme;
    }
    for (int i = n - 1; i >= 0; --i)
        if (height_scale(kTrackHeights[i]) < now - 1e-9) return kTrackHeights[i];
    return TrackHeight::Mini;
}

// The scale at which `rows` rows fill `view_px` of a view whose base row is
// `base_px`, within mini and extreme; 0 when the question has no answer.
inline double fit_scale(double view_px, double base_px, int rows) {
    if (rows <= 0 || !(view_px > 0.0) || !(base_px > 0.0)) return 0.0;
    return clamp_row_scale(view_px / (base_px * rows));
}

class RowPolicy {
public:
    virtual ~RowPolicy() = default;
    // False while every row is plain, so the controller keeps its uniform
    // geometry (no per-row vectors) for a session nobody has resized.
    virtual bool active() const = 0;
    virtual RowSpec row(int index, std::uint64_t track) const = 0;
};

}  // namespace sonora::ui
