// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tonal Trim (ADR-0333): the adaptive +/-3 dB master EQ. The sizes that
// follow from the sample rate and the quality, the user's settings and the
// fixed design constants. Neutral C++17 (ADR-0008); nothing here allocates.
#pragma once

#include <array>
#include <cstdint>

#include "sonora/rt.h"

namespace sonora::tonaltrim {

inline constexpr std::uint32_t kBands = 24;
inline constexpr double kLowestCentreHz = 30.0;
inline constexpr double kHighestCentreHz = 16000.0;

// The hard ceiling of the whole plugin, after the two correctors are summed
// (ADR-0333 §2): larger corrections belong to the static chain above.
inline constexpr double kMaxRangeDb = 3.0;
inline constexpr double kMinRangeDb = 0.5;
// The side channel in M/S mode: a wider image swing than this is the
// imager's job, not a tonal trim (plan §5).
inline constexpr double kSideMaxRangeDb = 1.5;
// Chatter control (plan §5): a band starts correcting when the combined
// difference reaches 0.5 dB and stops when it falls under 0.25 dB.
inline constexpr double kDeadZoneDb = 0.5;
inline constexpr double kReleaseZoneDb = kDeadZoneDb - 0.25;
// The tonal corrector's memory (plan §5: tau 3 s).
inline constexpr double kSlowTauSeconds = 3.0;
// A peak must stand this far above its own trend before it is cut.
inline constexpr double kPeakThresholdDb = 1.0;
// And above the estimator's own scatter: a short-time band level of noise
// is a chi-square variable, so its dB scatter is ~4.34 / sqrt(dof) (the
// decider's sigma, a conservative estimate of the dof). On 30 s of pink
// noise the largest excess measured 1.7 of those units in any band, Live or
// High; 2.5 keeps a 1.5x margin and still lets a +8 dB, 30 ms band burst
// through (test_decisions; ADR-0333 §3).
inline constexpr double kPeakSigmas = 2.5;
// A frame quieter than this (sum of band mean squares, -60 dB re full scale
// sine/2) is silence: the gains decay to 0 and the averages freeze.
inline constexpr double kSilencePower = 1e-6;
// A band whose own power is below this takes no part in the shape.
inline constexpr double kBandFloorPower = 1e-11;

enum class Quality : std::uint8_t { Live = 0, High = 1 };

// Everything sized from (rate, quality). The internal hop keeps ~2.67 ms at
// any rate (a power of two nearest 128 * rate / 48 kHz); the windows and
// the FIR scale with it, so the time constants mean the same thing at 44.1,
// 48 or 96 kHz.
struct Geometry {
    double rate = 48000.0;
    Quality quality = Quality::Live;
    std::uint32_t hop = 128;
    std::uint32_t analysis_n = 1024;  // STFT size (Hann)
    std::uint32_t fir_taps = 256;     // linear-phase FIR length
    std::uint32_t conv_n = 512;       // overlap-save FFT size >= hop + taps - 1
    std::uint32_t lookahead = 0;      // extra audio delay so cuts land on the event
    std::uint32_t history = 1024;     // per-channel input history kept
    // hop (the fixed grid's FIFO) + taps / 2 (linear phase) + lookahead.
    std::uint32_t latency = 256;
};

// False for a rate outside 8 kHz .. 384 kHz.
bool make_geometry(double rate, Quality quality, Geometry& out) noexcept;

struct Params {
    double depth = 0.5;         // 0 .. 1, scales the combined correction
    double range_db = 3.0;      // kMinRangeDb .. kMaxRangeDb
    double speed = 1.0;         // 0.5 .. 4, divides the smoothing time constants
    double tonal_weight = 0.5;  // 1 = tonal (slow) only, 0 = peaks (fast) only
    double low_hz = 30.0;       // bands whose centre is outside stay at 0 dB
    double high_hz = 16000.0;
    bool mid_side = false;      // false: linked stereo
    // The target shape in dB per band; only its shape counts (the mean over
    // the active bands is removed). All zero = Neutral: pink noise, i.e.
    // equal power per ERB band normalised by a 1/f reference (ADR-0333 §4).
    std::array<double, kBands> target_db{};
};

// Clamps every field into its range and replaces a non-finite one by the
// default, so nothing the host sends can lift the ceiling.
Params sanitize(const Params& p) noexcept SONORA_RT;

}  // namespace sonora::tonaltrim
