// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a Finisher publishes to its editor, through the same telemetry block
// as Tonal Trim (ADR-0345 section 3): two 24-point curves and eight meters,
// which is all the block holds (contracts/plugin telemetry.h: 2 curves, 8
// meters). The frame is a pure function of the core's state, computed into
// fixed arrays, so process() publishes it without allocating and a test
// compares it with the core directly.
//
//   applied: what the FIR applies to the Mid (or only) curve, per band:
//            spectral correction plus air, dB.
//   excess:  the measured long-term shape minus the target, per band, dB:
//            "measured against target" as one curve (> 0 too much).
//
// The Side curve and the target itself have no curve slot; an editor that
// wants the target draws the profile's data (profile.h).
#pragma once

#include <array>
#include <cmath>
#include <cstdint>

#include "sonora/finisher/core.h"
#include "sonora/rt.h"

namespace sonora::native::finisher_ui {

// Meter slots (UiHints::meters order).
enum : std::uint32_t {
    kMeterIn = 0,
    kMeterOut,
    kMeterGr,       // dB >= 0: compressor plus ceiling
    kMeterBalance,  // dB, L over R of the input (> 0 leans left)
    kMeterWidth,    // dB, Side over Mid of the input
    kMeterOpen,     // dB, high range against mid range re target (< 0 muffled)
    kMeterSat,      // percent of bands at the range ceiling
    kMeterTrimRms,  // dB RMS over the bands of the applied curve
    kMeterCount
};
enum : std::uint32_t { kCurveApplied = 0, kCurveExcess, kCurveCount };

inline constexpr std::uint32_t kPoints = finisher::kBands;
inline constexpr float kExcessLimitDb = 12.0f;
inline constexpr double kSatMarginDb = 0.05;

struct Frame {
    std::array<float, kPoints> applied{};
    std::array<float, kPoints> excess{};
    float balance_db = 0.0f;
    float width_db = 0.0f;
    float open_db = 0.0f;
    float sat_percent = 0.0f;
    float trim_rms_db = 0.0f;
};

inline float finite_or_zero(double v) noexcept SONORA_RT {
    return std::isfinite(v) ? static_cast<float>(v) : 0.0f;
}

// range_db: the Range control now. Saturation counts the bands whose
// SPECTRAL correction sits at it: there the source wants more than the
// Finisher gives, which is what the tips engine reports.
inline void make_frame(const finisher::FinisherCore& core, double range_db, Frame& f) noexcept SONORA_RT {
    const auto& applied = core.mid_gains();
    const auto& spectral = core.decider().gains();
    const auto& excess = core.decider().excess();
    double sum2 = 0.0;
    std::uint32_t pinned = 0;
    for (std::uint32_t b = 0; b < kPoints; ++b) {
        const float a = finite_or_zero(applied[b]);
        f.applied[b] = a;
        const float e = finite_or_zero(excess[b]);
        f.excess[b] = e > kExcessLimitDb ? kExcessLimitDb : (e < -kExcessLimitDb ? -kExcessLimitDb : e);
        sum2 += static_cast<double>(a) * a;
        if (range_db > 0.0 && std::fabs(spectral[b]) >= range_db - kSatMarginDb) ++pinned;
    }
    const bool ms = core.plan().mid_side;
    f.balance_db = ms ? finite_or_zero(core.balance().imbalance_db()) : 0.0f;
    f.width_db = ms ? finite_or_zero(core.width().width_db()) : 0.0f;
    f.open_db = finite_or_zero(core.air().open_db());
    f.sat_percent = 100.0f * static_cast<float>(pinned) / static_cast<float>(kPoints);
    f.trim_rms_db = static_cast<float>(std::sqrt(sum2 / kPoints));
}

}  // namespace sonora::native::finisher_ui
