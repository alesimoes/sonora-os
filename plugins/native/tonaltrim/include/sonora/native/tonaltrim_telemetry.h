// SPDX-License-Identifier: GPL-3.0-or-later
//
// What Tonal Trim publishes to its editor (ADR-0345 section 3, plan
// dsp.master_adaptive_eq section 14): two 24-point curves (what the trim
// applies, and what the analysis found in excess or missing) and the meters
// beyond the shared in/out. The frame is a pure function of the core's state
// and two scalars, computed into fixed arrays, so the processor calls it once
// per block without allocating and a test can compare it with the core
// directly. Curve and meter slots are the places in the tables below.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>

#include "sonora/native/ui_hints.h"
#include "sonora/rt.h"
#include "sonora/tonaltrim/core.h"

namespace sonora::native::tonaltrim_ui {

// Meter slots (UiHints::meters order: ADR-0345 / plan section 14).
enum : std::uint32_t { kMeterIn = 0, kMeterOut, kMeterSat, kMeterTrimRms, kMeterAbComp, kMeterRefLow, kMeterRefHigh, kMeterCount };
// Curve slots.
enum : std::uint32_t { kCurveApplied = 0, kCurveExcess, kCurveCount };

inline constexpr std::uint32_t kPoints = tonaltrim::kBands;
// The excess is the slow shape minus the target and can be large on a
// source far from it; the plot clamps at the ceiling of its axis.
inline constexpr float kExcessLimitDb = 12.0f;
// A band at the range ceiling within this margin counts as saturated: the
// trim wanted more than its +/-3 dB (or the Range knob) allows.
inline constexpr double kSatMarginDb = 0.05;

struct Frame {
    std::array<float, kPoints> applied{};
    std::array<float, kPoints> excess{};
    float sat_percent = 0.0f;  // share of the bands pinned at the range ceiling
    float trim_rms_db = 0.0f;  // RMS over the bands of the applied gain
};

inline float finite_or_zero(double v) noexcept SONORA_RT {
    return std::isfinite(v) ? static_cast<float>(v) : 0.0f;
}

// slot 0 of the core: the linked curve, or Mid in M/S.
inline void make_frame(const tonaltrim::TonalTrimCore& core, double range_db, Frame& f) noexcept SONORA_RT {
    const auto& g = core.gains(0);
    const auto& e = core.excess(0);
    double sum2 = 0.0;
    std::uint32_t pinned = 0;
    for (std::uint32_t b = 0; b < kPoints; ++b) {
        const float gv = finite_or_zero(g[b]);
        f.applied[b] = gv;
        float ev = finite_or_zero(e[b]);
        ev = ev > kExcessLimitDb ? kExcessLimitDb : (ev < -kExcessLimitDb ? -kExcessLimitDb : ev);
        f.excess[b] = ev;
        sum2 += static_cast<double>(gv) * gv;
        if (range_db > 0.0 && std::fabs(static_cast<double>(gv)) >= range_db - kSatMarginDb) ++pinned;
    }
    f.sat_percent = 100.0f * static_cast<float>(pinned) / static_cast<float>(kPoints);
    f.trim_rms_db = static_cast<float>(std::sqrt(sum2 / kPoints));
}

// The A/B compensation in dB: the level-match gain, scaled by how far the
// match is engaged (0 when off).
inline float ab_comp_db(double match_gain, double mix) noexcept SONORA_RT {
    if (!(match_gain > 0.0) || !(mix > 0.0)) return 0.0f;
    return finite_or_zero(mix * 20.0 * std::log10(match_gain));
}

}  // namespace sonora::native::tonaltrim_ui
