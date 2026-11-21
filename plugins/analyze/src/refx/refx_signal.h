// SPDX-License-Identifier: GPL-3.0-or-later
//
// Small signal helpers shared by the reference FX descriptors (ADR-0339,
// plan ai.reference_fx_analysis §5.2). Offline, allocates, double precision:
// these run once per stem on a worker thread, never in a `process`.
#pragma once

#include <cstddef>
#include <vector>

#include "sonora/analyze/refx_pipeline.h"

namespace sonora::analyze::refx {

// What a time-based descriptor may claim given the stem's measured leakage
// (plan §5.1): worse than -12 dB is capped at Approximate (the descriptors
// never claim more), worse than -6 dB is not reached at all for time-based
// effects (reverb, delay, modulation).
inline constexpr double kLeakApproxDb = -12.0;
inline constexpr double kLeakTimeBasedDb = -6.0;

// True when the stem is too contaminated for a time-based effect.
inline bool leak_blocks_time_based(const RefxStemAudio& stem) { return stem.leak_db > kLeakTimeBasedDb; }

// Mid and side of a planar stereo signal: (L+R)/2 and (L-R)/2.
void mid_side(const RefxStereo& in, std::vector<double>& mid, std::vector<double>& side);

// 2nd-order Butterworth band (high-pass at lo_hz then low-pass at hi_hz,
// RBJ cookbook biquads). lo_hz <= 0 or hi_hz >= 0.45 * rate skip that side.
// The bilinear transform's cramping near Nyquist is harmless here: the bands
// used stay at or below 8 kHz.
std::vector<double> band(const std::vector<double>& x, double rate, double lo_hz, double hi_hz);

// Normalised cross-correlation coefficient of a and b at lags
// -max_lag..+max_lag (index = lag + max_lag); positive lag = b delayed
// against a. Through the FFT, so a 10 s excerpt costs milliseconds.
std::vector<double> cross_correlation(const std::vector<double>& a, const std::vector<double>& b,
                                      std::size_t max_lag);

// Mean square in dB per frame of `hop` samples (floor -120 dB).
std::vector<double> frame_db(const std::vector<double>& x, std::size_t hop);

// p in 0..1 of a copy of v (nearest rank); 0 for an empty vector.
double percentile(std::vector<double> v, double p);

// The loudest `seconds` of the stem (by 0.5 s blocks), so a long reference
// costs the same as a short one (plan §5.3: a 10 s excerpt).
RefxStereo loudest_excerpt(const RefxStereo& in, double seconds);

}  // namespace sonora::analyze::refx
