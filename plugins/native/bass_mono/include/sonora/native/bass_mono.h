// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Bass Mono (ADR-0382, ADR-0011 N0): frequency-dependent stereo width.
// Folds the low end of the side signal toward the centre below a chosen
// frequency while everything above keeps its width, so double-tracked
// guitars hard left and right stay wide and the low end stays solid and
// mono-safe. M = (L+R)/2 is never touched; only S = (L-R)/2 goes through a
// complementary crossover and is recombined with two gains:
//     S' = width_low * LP(S) + width_high * HP(S),  L' = M + S',  R' = M - S'.
// So L'+R' = L+R for every setting. Zero latency. Plugin id `bass_mono`.
#pragma once

#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_bass_mono();

namespace bass_mono {
// Ids are append-only (param.h): a v2 point curve appends, never reorders.
enum : std::uint32_t {
    kBypass = 0,
    kFreq,       // "Mono below", 20-500 Hz, log
    kSlope,      // choice: 6 / 12 / 18 / 24 dB per octave, 4 = Clean (phase-true)
    kWidthLow,   // % of the side kept below the frequency
    kWidthHigh,  // % of the side kept above it
    // Appended by v2 (ADR-0388).
    kCleanLaw,   // CleanLaw: where Clean's fold sits against the dial
    kMonitor,    // hear what is removed: input minus output
    kParamCount,
};
enum : std::uint32_t { kSlope6 = 0, kSlope12, kSlope18, kSlope24, kSlopeClean, kSlopeCount };
// kCleanOld is the port default on purpose: a session stores only the values
// that were moved, so a missing one must be what the old build did. A new
// insert is seeded with Clean on kCleanDial by the DAW (ADR-0388).
enum CleanLaw : std::uint32_t { kCleanOld = 0, kCleanDial, kCleanLawCount };
// Meter slots. The band is what a one-pole at the dial passes, over 400 ms.
enum : std::uint32_t { kMeterIn = 0, kMeterOut, kMeterCorrIn, kMeterCorrOut, kMeterSideIn, kMeterSideOut, kMeterCount };
// No reading (the band under -90 dBFS): finite, since the telemetry block
// turns a NaN into 0, which would read as an uncorrelated band.
constexpr float kNoReading = -1000.0f;
}  // namespace bass_mono

}  // namespace sonora::native
