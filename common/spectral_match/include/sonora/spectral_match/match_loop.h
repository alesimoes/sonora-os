// SPDX-License-Identifier: GPL-3.0-or-later
//
// The closed loop's update rule (ADR-0379 §5): after each pass the curve moves
// by what is still missing, measured through the real plugins by the caller.
//   curve += step * (target_db - measured_db)    per bin, then clamped
// where both are loudness-aligned (their mean over the matched range, power
// weighted by the measured spectrum, is made equal first, so the filter does
// not chase level) and smoothed at `octave_fraction`. The caller renders and
// measures; this module only updates and judges. Offline only; allocates.
//
// Range (owner, 2026-12-15): every line from 25 Hz to 16 kHz, the whole
// guitar range. A line whose source is more than `floor_below_peak_db` under
// the source's own peak has nothing to match: it is never matched (it keeps the
// curve's level, flat gain) and is reported; past the range ends the gain fades
// to that level. Lines held at a limit do not set the level alignment. A line whose wanted gain lies past -24..+12 dB is held
// at the limit and reported with the gain it asked for.
#pragma once

#include <cstddef>
#include <utility>
#include <vector>

#include "sonora/spectral_match/gain_curve.h"

namespace sonora::spectral_match {

constexpr int kMaxPasses = 50;
constexpr double kMatchLowHz = 25.0;
constexpr double kMatchHighHz = 16000.0;
constexpr double kSourceFloorDb = 60.0;  // below the source's peak: no signal to match there

struct LoopSettings {
    double octave_fraction = 1.0 / 96.0;  // smoothing of the spectra compared
    double step = 0.8;                    // fraction of the residual applied a pass
    double tolerance_db = 1.5;            // the user's match tolerance
    double low_hz = kMatchLowHz;
    double high_hz = kMatchHighHz;
    double floor_below_peak_db = kSourceFloorDb;
};

// The lines the loop works on: [lo, hi] and, inside it, which carry signal.
struct LineMask {
    std::size_t lo = 0, hi = 0;
    std::vector<char> live;  // kBins; 0 outside [lo, hi] and under the floor
};

// From the source's power (the bounce before the filter), so a line cut far
// down by the filter itself never turns into "no signal".
LineMask match_lines(const std::vector<double>& source_power, double sample_rate, const LoopSettings& s);

// Contiguous runs of in-range lines under the floor, as [low_hz, high_hz].
std::vector<std::pair<double, double>> floor_runs(const LineMask& m, double sample_rate);

// A line the filter's range could not give: the gain it would need, and the
// gain it had in the pass that was measured (at the limit).
struct CappedLine {
    double hz = 0.0;
    double requested_db = 0.0;
    double achieved_db = 0.0;
};

struct PassResult {
    double max_error_db = 0.0;    // largest |target - measured| over the live lines, after level alignment
    double worst_hz = 0.0;
    bool within = false;          // max_error_db <= tolerance
    std::size_t clamped = 0;      // bins that hit the limits this pass (the filter's precision spent)
    std::vector<CappedLine> capped;  // every live line whose wanted gain is past a limit, this pass
};

// target_power and measured_power: power per bin (power_spectrum). Updates `g`
// unless the pass is already within tolerance (then `g` is the answer). Only
// lines live in `mask` are judged or moved.
PassResult update_curve(GainCurve& g, const std::vector<double>& target_power, const std::vector<double>& measured_power,
                        const LoopSettings& s, const LineMask& mask);

// The same with the mask taken from `measured_power` (each pass's own).
PassResult update_curve(GainCurve& g, const std::vector<double>& target_power, const std::vector<double>& measured_power,
                        const LoopSettings& s);

}  // namespace sonora::spectral_match
