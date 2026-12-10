// SPDX-License-Identifier: GPL-3.0-or-later
//
// The vertical scale of an automation lane (ADR-0364 §1-2): which window of
// values the lane's height shows, and the maths between a value, a position
// in the lane and a pixel. Pure and Qt-free, so a unit test drives it and
// the scene and the drag handlers share one answer.
//
// A fixed span maps dB to position linearly inside a window centred on
// `centre`; Full is today's view and delegates to lane_position() and
// lane_value() unchanged. Pan has its own spans (25/50/100 % of the half
// range); the value of a lane is the contract's own unit (dB, or -1..+1 for
// pan), nothing is converted.
#pragma once

#include <string>
#include <vector>

#include "sonora/model/model.h"

namespace sonora::ui {

enum class LaneSpan { Db3, Db6, Db12, Db24, Fit, Full, Pan25, Pan50, Pan100 };

struct LaneGridline {
    float value;
    float position;  // 0 at the bottom to 1 at the top, inside the window
    bool major;      // carries a label: every 3 dB, every 0.5 of pan
};

struct LaneScale {
    model::AutomationParam param = model::AutomationParam::Volume;
    LaneSpan span = LaneSpan::Db6;
    float centre = 0.0f;
    float fit_half = 6.0f;  // the half-window of Fit, set by fit()

    // The default a lane opens at: +-6 dB (pan: the whole range), centred on
    // `value` rounded to 1 dB (pan: 0.05). NaN and -inf centre on 0.
    static LaneScale opened(model::AutomationParam p, float value);

    // Half the window in value units (dB or pan). Full is the whole range.
    float half_span() const;
    bool is_full() const;

    // Position of `value`, clamped to [0, 1]: a value outside the window is
    // pinned to the edge, never moved. NaN reads as the bottom.
    float position(float value) const;
    // -1 below the window, +1 above, 0 inside (the out-of-range edge tick).
    int outside(float value) const;
    // The value at `position`, kept in the lane's range.
    float value(float position) const;

    // Pixels from the top of a lane `height_px` tall, as the scene draws.
    float pixel_of(float value, float height_px) const;
    float value_at_pixel(float y_px, float height_px) const;

    // Gridlines at a step of 1, 3 or 6 dB (pan: 0.1, 0.25, 0.5), the smallest
    // that keeps lines at least kMinGridPx apart; none when even the widest
    // does not fit, and none in Full (the taper has no even step).
    std::vector<LaneGridline> gridlines(float height_px) const;

    // `value` snapped for a drag: 0.5 dB in a window up to +-6, 1 dB in a
    // wider one, 0.01 for pan. `free` (Ctrl held) and Full return it as is.
    float snap(float value, bool free) const;

    // Zoom one span in or out along +-3, +-6, +-12, +-24, Full (pan: 25, 50,
    // 100 %); the centre stays. A span at the end of the list stays.
    LaneScale zoomed_in() const;
    LaneScale zoomed_out() const;
    // The centre moved by `steps` of 1 dB (pan: 0.05), kept in range.
    LaneScale scrolled(int steps) const;
};

inline constexpr float kMinGridPx = 6.0f;

// What the lane header's scale button says: "±6 dB", "Fit", "Full", "±50 %".
// UTF-8; `key` is the stable word the header's menu sends back.
std::string lane_span_label(const LaneScale& scale);
const char* lane_span_key(LaneSpan span);
// False for a key no span has.
bool lane_span_from_key(const std::string& key, LaneSpan& out);

// The index of the breakpoint nearest `at` and `position` (a lane position
// under `scale`) within the slops, -1 when none. A point outside the window
// is pinned to its edge only to be seen: it is never taken, so a press at the
// edge cannot move a value the view does not show.
int point_near_in_window(const model::AutomationLane* lane, const LaneScale& scale,
                         model::Frames at, double position, double slop_frames,
                         double slop_position);

// Fit: a window around `values` with a 1 dB margin (pan 0.05) on each side,
// at least +-1 dB, centred on the middle of what they cover. Non-finite
// values and the fader's silence floor (-144 dB) are ignored; none left
// gives LaneScale::opened(p, 0).
LaneScale fit_lane_scale(model::AutomationParam p, const std::vector<float>& values);

}  // namespace sonora::ui
