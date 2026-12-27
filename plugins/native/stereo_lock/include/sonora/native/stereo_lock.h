// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Stereo Lock (ADR-0383, ADR-0011 N1): per-band left/right balance and
// correlation correction for a bus. Six Linkwitz-Riley bands per channel;
// each band's level imbalance is evened out with opposite, power-preserving
// gains, and a band whose correlation is below its target has its side
// narrowed (never widened, mid untouched). Each band can then compress its mid,
// its side or both (ADR-0388). The stereo output is always the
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
    // Appended by v2 (ADR-0388).
    kLaw = kBand0 + 4 * kBands,  // Law: which narrowing law and ballistics run
    kStrength,                   // %, scales every band's two depths (kLawV2)
    kMonitor,                    // Monitor: what reaches the output
    kBandV2_0,                   // kBandV2_0 + kBandV2Stride * b + BandV2 field
    kParamCount = kBandV2_0 + 12 * kBands,
};
// The port default is kLawLegacy on purpose: a session stores only the values
// that were moved, so a missing one must be what the old build did. A new
// insert is seeded with kLawV2 by the DAW (ADR-0388).
enum Law : std::uint32_t { kLawLegacy = 0, kLawV2, kLawCount };
enum Monitor : std::uint32_t { kMonitorStereo = 0, kMonitorMid, kMonitorSide, kMonitorRemoved, kMonitorCount };
enum Compress : std::uint32_t { kCompressOff = 0, kCompressMid, kCompressSide, kCompressBoth, kCompressCount };
constexpr std::uint32_t kBandStride = 4;
constexpr std::uint32_t kBandV2Stride = 12;
enum : std::uint32_t { kFieldBalance = 0, kFieldMax, kFieldTarget, kFieldAmount };
constexpr std::uint32_t band_param(std::uint32_t band, std::uint32_t field) {
    return kBand0 + kBandStride * band + field;
}
enum : std::uint32_t {
    kFieldBalDepth = 0,  // %, share of the L/R difference corrected (kLawV2)
    kFieldDepth,         // %, share in dB of the narrowing the target asks (kLawV2)
    kFieldRange,         // dB, the most the side is turned down (kLawV2)
    kFieldAttack,        // ms (kLawV2)
    kFieldRelease,       // ms (kLawV2)
    kFieldSolo,
    kFieldComp,          // Compress
    kFieldCompThreshold,
    kFieldCompRatio,
    kFieldCompAttack,
    kFieldCompRelease,
    kFieldCompGain,
};
constexpr std::uint32_t band_v2_param(std::uint32_t band, std::uint32_t field) {
    return kBandV2_0 + kBandV2Stride * band + field;
}
// Telemetry: four curves (the contract's most), one unit each. A curve is a
// run of series, each one point per band, low band first (curve_point).
enum : std::uint32_t { kCurveBalance = 0, kCurveCorrelation, kCurveWidth, kCurveReduction, kCurveCount };
enum : std::uint32_t { kSeriesIn = 0, kSeriesOut, kSeriesApplied };  // balance, correlation (no Applied), width
enum : std::uint32_t { kSeriesMid = 0, kSeriesSide };                // reduction
constexpr std::uint32_t curve_point(std::uint32_t series, std::uint32_t band) { return series * kBands + band; }
// A point with no reading (its band below -90 dBFS on both sides, or no audio
// yet). Finite and far outside every curve's range: the telemetry block turns a
// NaN into 0 and counts it as a fault (contracts/plugin telemetry.h set_curve),
// and 0 would read as a perfectly balanced, uncorrelated band.
constexpr float kNoReading = -1000.0f;
}  // namespace stereo_lock

}  // namespace sonora::native
