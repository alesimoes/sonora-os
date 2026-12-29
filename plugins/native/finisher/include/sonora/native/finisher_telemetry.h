// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a Finisher publishes to its editor, through the same telemetry block
// as Tonal Trim (ADR-0345 section 3): four 24-point curves (ADR-0352 raised
// the block's two to four for this) and eight meters. The frame is a pure function of the core's state, computed into
// fixed arrays, so process() publishes it without allocating and a test
// compares it with the core directly.
//
//   applied: what the FIR applies to the Mid (or only) curve, per band:
//            spectral correction plus air, dB.
//   excess:  the measured long-term shape minus the target, per band, dB:
//            "measured against target" as one curve (> 0 too much).
//   side:    what the FIR applies to the Side: `applied` plus the per-band
//            width offset. Equal to `applied` on a mono instance and in
//            the Track variant (one curve for both channels).
//   target:  the spectral target in force (profile or file, mid-glide
//            included), dB re pink noise, its mean over the bands inside
//            the limits removed: the shape the decider steers to.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>

#include "sonora/finisher/core.h"
#include "sonora/rt.h"

namespace sonora::native::finisher_ui {

// Meter slots (UiHints::meters order).
enum : std::uint32_t {
    // Slots 0..2 are the telemetry contract's fixed ones (ADR-0272: the
    // engine samples slot 0 for the gain-reduction history).
    kMeterGr = 0,   // dB >= 0: the compressor's gain reduction alone (ADR-0356 decision 4)
    kMeterIn,
    kMeterOut,
    kMeterBalance,  // dB, L over R of the input (> 0 leans left)
    kMeterWidth,    // dB, Side over Mid of the input
    kMeterOpen,     // dB, high range against mid range re target (< 0 muffled)
    kMeterGrCeiling,  // dB >= 0: the true-peak ceiling's gain reduction (never summed with kMeterGr)
    kMeterTrimRms,  // dB RMS over the bands of the applied curve
    kMeterCount
};
enum : std::uint32_t { kCurveApplied = 0, kCurveExcess, kCurveSide, kCurveTarget, kCurveCount };

inline constexpr std::uint32_t kPoints = finisher::kBands;
inline constexpr float kExcessLimitDb = 12.0f;
inline constexpr float kTargetLimitDb = 24.0f;

struct Frame {
    std::array<float, kPoints> applied{};
    std::array<float, kPoints> excess{};
    std::array<float, kPoints> side{};
    std::array<float, kPoints> target{};
    float balance_db = 0.0f;
    float width_db = 0.0f;
    float open_db = 0.0f;
    float trim_rms_db = 0.0f;
};

inline float finite_or_zero(double v) noexcept SONORA_RT {
    return std::isfinite(v) ? static_cast<float>(v) : 0.0f;
}

// The old `sat` meter (share of bands pinned at Range) is not published any
// more: the host derives it from the `applied` curve and `range` ("at range
// N/24", ADR-0356 decision 4).
inline void make_frame(const finisher::FinisherCore& core, Frame& f) noexcept SONORA_RT {
    const auto& applied = core.mid_gains();
    const bool follow = core.hold().mode() == finisher::Hold::Mode::Follow;
    const auto& excess = follow ? core.decider().excess() : core.hold().curves().excess;
    const finisher::Params& p = core.params();
    const double lo = p.low_hz > p.profile.low_hz ? p.low_hz : p.profile.low_hz;
    const double hi = p.high_hz < p.profile.high_hz ? p.high_hz : p.profile.high_hz;
    double target_mean = 0.0;
    std::uint32_t inside = 0;
    for (std::uint32_t b = 0; b < kPoints; ++b) {
        if (core.centres()[b] < lo || core.centres()[b] > hi) continue;
        target_mean += p.profile.target_db[b];
        ++inside;
    }
    if (inside > 0) target_mean /= inside;
    double sum2 = 0.0;
    for (std::uint32_t b = 0; b < kPoints; ++b) {
        const float a = finite_or_zero(applied[b]);
        f.applied[b] = a;
        f.side[b] = finite_or_zero(core.side_gains()[b]);
        const float t = finite_or_zero(p.profile.target_db[b] - target_mean);
        f.target[b] = t > kTargetLimitDb ? kTargetLimitDb : (t < -kTargetLimitDb ? -kTargetLimitDb : t);
        const float e = finite_or_zero(excess[b]);
        f.excess[b] = e > kExcessLimitDb ? kExcessLimitDb : (e < -kExcessLimitDb ? -kExcessLimitDb : e);
        sum2 += static_cast<double>(a) * a;
    }
    const bool ms = core.plan().mid_side;
    f.balance_db = ms ? finite_or_zero(core.balance().imbalance_db()) : 0.0f;
    f.width_db = ms ? finite_or_zero(core.width().width_db()) : 0.0f;
    f.open_db = finite_or_zero(core.air().open_db());
    f.trim_rms_db = static_cast<float>(std::sqrt(sum2 / kPoints));
    // While Analyze measures there is no trim to report: -1 .. -2 says how
    // far it is (the eight meter slots are all taken).
    if (core.hold().mode() == finisher::Hold::Mode::Analysing)
        f.trim_rms_db = static_cast<float>(-1.0 - core.hold().progress());
}

}  // namespace sonora::native::finisher_ui
