// SPDX-License-Identifier: GPL-3.0-or-later
//
// The closed loop's update rule (ADR-0379 §5): after each pass the curve moves
// by what is still missing, measured through the real plugins by the caller.
//   curve += step * (target_db - measured_db)    per bin, then clamped
// where both are loudness-aligned (their mean over the matched range, power
// weighted by the measured spectrum, is made equal first, so the filter does
// not chase level) and smoothed at `octave_fraction`. The caller renders and
// measures; this module only updates and judges. Offline only; allocates.
#pragma once

#include <cstddef>
#include <vector>

#include "sonora/spectral_match/gain_curve.h"

namespace sonora::spectral_match {

constexpr int kMaxPasses = 50;
constexpr double kMatchLowHz = 80.0;
constexpr double kMatchHighHz = 10000.0;

struct LoopSettings {
    double octave_fraction = 1.0 / 96.0;  // smoothing of the spectra compared
    double step = 0.8;                    // fraction of the residual applied a pass
    double tolerance_db = 1.5;            // the user's match tolerance
};

struct PassResult {
    double max_error_db = 0.0;    // largest |target - measured| over 80 Hz-10 kHz, after level alignment
    double worst_hz = 0.0;
    bool within = false;          // max_error_db <= tolerance
    std::size_t clamped = 0;      // bins that hit the limits this pass (the filter's precision spent)
};

// target_power and measured_power: power per bin (power_spectrum). Updates `g`
// unless the pass is already within tolerance (then `g` is the answer).
PassResult update_curve(GainCurve& g, const std::vector<double>& target_power, const std::vector<double>& measured_power,
                        const LoopSettings& s);

}  // namespace sonora::spectral_match
