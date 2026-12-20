// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Stereo Lock (ADR-0383, ADR-0011 N1): per-band left/right balance and
// correlation correction for a bus. Six Linkwitz-Riley bands per channel;
// each band's level imbalance is evened out with opposite, power-preserving
// gains, and a band whose correlation is below its target has its side
// narrowed (never widened, mid untouched). The stereo output is always the
// bands' sum plus the corrections, out = sum_b band_b + MIX * (corrected_b -
// band_b), so each correction is in phase with the band it corrects and the
// splitter's all-pass phase never switches in or out. Bit-exact in BYPASS
// and in the mono layout. Zero latency. Plugin id `stereo_lock`.
#pragma once

#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_stereo_lock();

namespace stereo_lock {
constexpr std::uint32_t kBands = 6;
constexpr std::uint32_t kCrossovers = kBands - 1;
// Ids are append-only (param.h).
enum : std::uint32_t {
    kBypass = 0,
    kMix,        // %
    kOutput,     // dB
    kThreshold,  // dB of imbalance left alone
    kWindow,     // ms, the trackers' time constant
    kAttack,     // ms, a correction growing
    kRelease,    // ms, a correction relaxing
    kXover1,     // Hz, kXover1 + i for crossover i
    kBand0 = kXover1 + kCrossovers,  // kBand0 + kBandStride * b + field
    kParamCount = kBand0 + 4 * kBands,
};
constexpr std::uint32_t kBandStride = 4;
enum : std::uint32_t { kFieldBalance = 0, kFieldMax, kFieldTarget, kFieldAmount };
constexpr std::uint32_t band_param(std::uint32_t band, std::uint32_t field) {
    return kBand0 + kBandStride * band + field;
}
// Telemetry curves, one point per band (low band first).
enum : std::uint32_t { kCurveBalanceIn = 0, kCurveBalanceOut, kCurveCorrIn, kCurveCorrOut, kCurveCount };
// A point with no reading (its band below -90 dBFS on both sides, or no audio
// yet). Finite and far outside every curve's range: the telemetry block turns a
// NaN into 0 and counts it as a fault (contracts/plugin telemetry.h set_curve),
// and 0 would read as a perfectly balanced, uncorrelated band.
constexpr float kNoReading = -1000.0f;
}  // namespace stereo_lock

}  // namespace sonora::native
