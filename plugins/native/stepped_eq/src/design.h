// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the processor, its analytic response and its suite agree on: the
// stepped frequencies, the Q law and the section a band designs (ADR-0408).
// The values are ours; they are not a particular unit's.
#pragma once

#include <array>
#include <cmath>

#include "sonora/dsp/biquad.h"
#include "sonora/dsp/math.h"
#include "sonora/native/stepped_eq.h"

namespace sonora::native::stepped_eq {

constexpr int kBands = 4;  // low, low mid, high mid, high
constexpr int kSteps = 7;
constexpr double kFreqs[kBands][kSteps] = {
    {30.0, 40.0, 60.0, 100.0, 200.0, 300.0, 400.0},
    {80.0, 150.0, 200.0, 300.0, 500.0, 700.0, 1000.0},
    {800.0, 1500.0, 2500.0, 3500.0, 5000.0, 8000.0, 10000.0},
    {2500.0, 5000.0, 7000.0, 10000.0, 12000.0, 15000.0, 20000.0},
};
constexpr double kMaxGainDb = 12.0;

// Proportional Q: linear in the gain's magnitude, so a cut narrows as a boost
// does. With the cookbook's bell (analog_prototype), Q is the bandwidth at
// half the gain in dB: f0 / 0.6 at the flat end, f0 / 2.2 at +/-12 dB.
constexpr double kLawQAtZero = 0.6;
constexpr double kLawQAtFull = 2.2;
inline double law_q(double gain_db) noexcept {
    return kLawQAtZero + (kLawQAtFull - kLawQAtZero) * std::fmin(std::fabs(gain_db), kMaxGainDb) / kMaxGainDb;
}

// The Q switch of the outer bands: position 0 is the law.
constexpr int kQPositions = 5;
constexpr double kManualQ[kQPositions] = {0.0, 0.5, 1.0, 2.0, 3.0};

// A shelf has no proportional law: flat (Butterworth) on AUTO. A held Q is
// the number on the switch, shelf or bell: above 0.7 a shelf overshoots on
// both sides of its corner (at Q 3 and +12 dB, about +19 dB).
constexpr double kShelfQ = 0.7071067811865476;

struct Band {
    double freq_hz;
    double gain_db;
    double manual_q;  // the held Q
    double manual;    // 0 the law, 1 the held Q; between while the switch glides
    bool shelf;
};

inline dsp::FilterSpec band_spec(int b, const Band& v, double sample_rate) noexcept {
    const double base = v.shelf ? kShelfQ : law_q(v.gain_db);
    const double q = base + v.manual * (v.manual_q - base);
    const dsp::Shape shape = !v.shelf ? dsp::Shape::Peak : b == 0 ? dsp::Shape::LowShelf : dsp::Shape::HighShelf;
    // A corner at or above Nyquist cannot be designed at this rate; it is
    // moved just under it. Every step is under it from 44.1 kHz up.
    return {shape, std::fmin(v.freq_hz, dsp::kMaxFreqRatio * sample_rate), q, v.gain_db};
}

struct BandParams {
    std::uint32_t freq, gain;
    int shape, q;  // parameter index, -1 for a middle band
};
constexpr BandParams kBandParams[kBands] = {
    {kLowFreq, kLowGain, kLowShape, kLowQ},
    {kLowMidFreq, kLowMidGain, -1, -1},
    {kHighMidFreq, kHighMidGain, -1, -1},
    {kHighFreq, kHighGain, kHighShape, kHighQ},
};

}  // namespace sonora::native::stepped_eq
