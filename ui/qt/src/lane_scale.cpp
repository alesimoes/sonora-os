// SPDX-License-Identifier: GPL-3.0-or-later
#include "lane_scale.h"

#include <algorithm>
#include <cmath>

#include "automation_edit.h"
#include "fader_taper.h"

namespace sonora::ui {

using model::AutomationParam;

namespace {

constexpr float kFitMarginDb = 1.0f;  // ADR-0364: the points in view plus 1 dB
constexpr float kFitMarginPan = 0.05f;
constexpr float kFitMinHalf = 1.0f;
constexpr float kPanScroll = 0.05f;

bool is_pan(AutomationParam p) { return p == AutomationParam::Pan; }
// Only these lanes have a dB window; the rest (plugin, mute, sends) stay Full.
bool has_window(AutomationParam p) {
    return p == AutomationParam::Volume || p == AutomationParam::VolumeTrim || is_pan(p);
}

float range_min(AutomationParam p) { return clamp_lane_value(p, -1.0e9f); }
float range_max(AutomationParam p) { return clamp_lane_value(p, 1.0e9f); }

float full_half(AutomationParam p) { return (range_max(p) - range_min(p)) / 2.0f; }

float round_to(float v, float step) { return std::round(v / step) * step; }

// A value a window can be centred on or fitted to. The fader's silence floor
// (-144 dB, written "-inf") is not one: a fade to silence would otherwise
// stretch a Fit window over 144 dB, or open a window on nothing but floor.
bool usable(AutomationParam p, float v) {
    return std::isfinite(v) && (is_pan(p) || v > kFaderSilenceDb);
}

}  // namespace

LaneScale LaneScale::opened(AutomationParam p, float value) {
    LaneScale s;
    s.param = p;
    if (!has_window(p)) {
        s.span = LaneSpan::Full;
        return s;
    }
    const float v = usable(p, value) ? value : 0.0f;
    if (is_pan(p)) {
        s.span = LaneSpan::Pan100;
        s.centre = 0.0f;
        return s;
    }
    s.span = LaneSpan::Db6;
    s.centre = std::clamp(round_to(v, 1.0f), range_min(p), range_max(p));
    return s;
}

float LaneScale::half_span() const {
    switch (span) {
        case LaneSpan::Db3: return 3.0f;
        case LaneSpan::Db6: return 6.0f;
        case LaneSpan::Db12: return 12.0f;
        case LaneSpan::Db24: return 24.0f;
        case LaneSpan::Fit: return fit_half;
        case LaneSpan::Pan25: return 0.25f;
        case LaneSpan::Pan50: return 0.5f;
        case LaneSpan::Pan100: return 1.0f;
        case LaneSpan::Full: break;
    }
    return full_half(param);
}

bool LaneScale::is_full() const {
    return span == LaneSpan::Full || !has_window(param) || span == LaneSpan::Pan100;
}

float LaneScale::position(float v) const {
    if (!has_window(param) || span == LaneSpan::Full) return lane_position(param, v);
    if (std::isnan(v)) return 0.0f;
    const float pos = 0.5f + (v - centre) / (2.0f * half_span());
    return std::clamp(pos, 0.0f, 1.0f);
}

int LaneScale::outside(float v) const {
    if (is_full() || std::isnan(v)) return 0;
    const float h = half_span();
    if (v < centre - h) return -1;
    if (v > centre + h) return 1;
    return 0;
}

float LaneScale::value(float pos) const {
    if (!has_window(param) || span == LaneSpan::Full) return lane_value(param, pos);
    pos = std::clamp(pos, 0.0f, 1.0f);
    return clamp_lane_value(param, centre + (pos - 0.5f) * 2.0f * half_span());
}

float LaneScale::pixel_of(float v, float height_px) const {
    return (1.0f - position(v)) * height_px;
}

float LaneScale::value_at_pixel(float y_px, float height_px) const {
    if (!(height_px > 0.0f)) return value(0.5f);
    return value(1.0f - y_px / height_px);
}

std::vector<LaneGridline> LaneScale::gridlines(float height_px) const {
    std::vector<LaneGridline> out;
    if (is_full() || !(height_px > 0.0f)) return out;
    static const float kDbSteps[] = {1.0f, 3.0f, 6.0f};
    static const float kPanSteps[] = {0.1f, 0.25f, 0.5f};
    const float* steps = is_pan(param) ? kPanSteps : kDbSteps;
    const float major_every = is_pan(param) ? 0.5f : 3.0f;
    const float h = half_span();
    float step = 0.0f;
    for (int i = 0; i < 3; ++i) {
        if (steps[i] / (2.0f * h) * height_px >= kMinGridPx) {
            step = steps[i];
            break;
        }
    }
    if (step == 0.0f) return out;
    const double eps = 1e-4;
    const long first = static_cast<long>(std::ceil((centre - h) / step - eps));
    const long last = static_cast<long>(std::floor((centre + h) / step + eps));
    for (long k = first; k <= last; ++k) {
        const float v = static_cast<float>(k * static_cast<double>(step));
        const double m = std::fmod(std::abs(static_cast<double>(v)), major_every);
        const bool major = step >= major_every || m < eps || major_every - m < eps;
        out.push_back({v == 0.0f ? 0.0f : v, position(v), major});
    }
    return out;
}

float LaneScale::snap(float v, bool free) const {
    // Pan100 is the whole pan range but still snaps to 1 %; only Full (the
    // taper) and lanes without a window keep the raw value.
    if (free || span == LaneSpan::Full || !has_window(param) || !std::isfinite(v)) return v;
    const float step = is_pan(param) ? 0.01f : (half_span() <= 6.0f ? 0.5f : 1.0f);
    return clamp_lane_value(param, round_to(v, step));
}

namespace {

// The spans zoomed along, narrowest first, with their half-windows. Static
// arrays: a zoom is a key press or a wheel tick and allocates nothing.
struct SpanStop {
    LaneSpan span;
    float half;  // 0 for Full: the lane's whole range, which depends on the param
};

constexpr SpanStop kPanStops[] = {{LaneSpan::Pan25, 0.25f}, {LaneSpan::Pan50, 0.5f},
                                  {LaneSpan::Pan100, 1.0f}};
constexpr SpanStop kDbStops[] = {{LaneSpan::Db3, 3.0f}, {LaneSpan::Db6, 6.0f},
                                 {LaneSpan::Db12, 12.0f}, {LaneSpan::Db24, 24.0f},
                                 {LaneSpan::Full, 0.0f}};

template <typename F>
void for_each_stop(AutomationParam p, F&& f) {
    if (is_pan(p)) {
        for (const SpanStop& st : kPanStops) f(st.span, st.half);
    } else {
        for (const SpanStop& st : kDbStops) {
            f(st.span, st.span == LaneSpan::Full ? full_half(p) : st.half);
        }
    }
}

}  // namespace

LaneScale LaneScale::zoomed_in() const {
    LaneScale s = *this;
    if (!has_window(param)) return s;
    const float cur = half_span();
    for_each_stop(param, [&](LaneSpan span, float half) {
        if (half < cur - 1e-4f) s.span = span;  // the widest one below
    });
    return s;
}

LaneScale LaneScale::zoomed_out() const {
    LaneScale s = *this;
    if (!has_window(param)) return s;
    const float cur = half_span();
    bool found = false;
    for_each_stop(param, [&](LaneSpan span, float half) {
        if (found || !(half > cur + 1e-4f)) return;
        found = true;  // the narrowest one above
        s.span = span;
        if (span == LaneSpan::Pan100) s.centre = 0.0f;  // the whole range is not offset
    });
    return s;
}

LaneScale LaneScale::scrolled(int steps) const {
    LaneScale s = *this;
    if (!has_window(param) || is_full()) return s;
    const float step = is_pan(param) ? kPanScroll : 1.0f;
    s.centre = std::clamp(centre + static_cast<float>(steps) * step, range_min(param),
                          range_max(param));
    return s;
}

LaneScale fit_lane_scale(AutomationParam p, const std::vector<float>& values) {
    float lo = 0.0f, hi = 0.0f;
    bool any = false;
    for (const float v : values) {
        if (!usable(p, v)) continue;
        lo = any ? std::min(lo, v) : v;
        hi = any ? std::max(hi, v) : v;
        any = true;
    }
    if (!any || !has_window(p)) return LaneScale::opened(p, 0.0f);
    LaneScale s;
    s.param = p;
    s.span = LaneSpan::Fit;
    s.centre = std::clamp((lo + hi) / 2.0f, range_min(p), range_max(p));
    const float margin = is_pan(p) ? kFitMarginPan : kFitMarginDb;
    const float least = is_pan(p) ? kFitMarginPan : kFitMinHalf;
    s.fit_half = std::min(std::max((hi - lo) / 2.0f + margin, least), full_half(p));
    return s;
}

int point_near_in_window(const model::AutomationLane* lane, const LaneScale& scale,
                         model::Frames at, double position, double slop_frames,
                         double slop_position) {
    if (lane == nullptr) return -1;
    int best = -1;
    double best_d = 3.0;
    for (std::size_t i = 0; i < lane->points.size(); ++i) {
        const model::AutomationPoint& q = lane->points[i];
        if (scale.outside(q.value) != 0) continue;
        const double dx = std::abs(static_cast<double>(q.at - at)) / slop_frames;
        const double dy = std::abs(scale.position(q.value) - position) / slop_position;
        if (dx > 1.0 || dy > 1.0) continue;
        const double d = dx * dx + dy * dy;
        if (d < best_d) {
            best_d = d;
            best = static_cast<int>(i);
        }
    }
    return best;
}

const char* lane_span_key(LaneSpan span) {
    switch (span) {
        case LaneSpan::Db3: return "3";
        case LaneSpan::Db6: return "6";
        case LaneSpan::Db12: return "12";
        case LaneSpan::Db24: return "24";
        case LaneSpan::Fit: return "fit";
        case LaneSpan::Full: return "full";
        case LaneSpan::Pan25: return "pan25";
        case LaneSpan::Pan50: return "pan50";
        case LaneSpan::Pan100: return "pan100";
    }
    return "full";
}

bool lane_span_from_key(const std::string& key, LaneSpan& out) {
    for (const LaneSpan s : {LaneSpan::Db3, LaneSpan::Db6, LaneSpan::Db12, LaneSpan::Db24,
                             LaneSpan::Fit, LaneSpan::Full, LaneSpan::Pan25, LaneSpan::Pan50,
                             LaneSpan::Pan100}) {
        if (key == lane_span_key(s)) {
            out = s;
            return true;
        }
    }
    return false;
}

std::string lane_span_label(const LaneScale& scale) {
    switch (scale.span) {
        case LaneSpan::Db3: return "\xC2\xB1" "3 dB";
        case LaneSpan::Db6: return "\xC2\xB1" "6 dB";
        case LaneSpan::Db12: return "\xC2\xB1" "12 dB";
        case LaneSpan::Db24: return "\xC2\xB1" "24 dB";
        case LaneSpan::Pan25: return "\xC2\xB1" "25 %";
        case LaneSpan::Pan50: return "\xC2\xB1" "50 %";
        case LaneSpan::Pan100: return "\xC2\xB1" "100 %";
        case LaneSpan::Fit: return "Fit";
        case LaneSpan::Full: break;
    }
    return "Full";
}

}  // namespace sonora::ui
