// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Clip: a transparent peak clipper for the master, ahead of the limiter
// (plan native-clip). It lowers the crest factor so the limiter after it has
// less to do and pumps less.
//
//   input gain -> [Off: residual ADAA at the session rate |
//                  Eco/Standard/High: oversample up -> curve -> down]
//              -> output gain -> sample-peak guard (hard clamp at the ceiling)
//
// The curve is the identity up to the knee start k = ceiling * 10^(-softness
// * 6 dB / 20), then a C1 quadratic knee that reaches the ceiling with zero
// slope at 2 * ceiling - k, flat beyond. Softness 0 is a hard clip. Below k
// the signal is exactly untouched.
//
// Parameters:
// - Input 0..+18 dB ahead of the curve. Ceiling -12..0 dBFS (sample peak: the
//   limiter after it owns true peak). Softness 0..100 %: the knee reaches
//   down 0..6 dB below the ceiling. Output -12..+6 dB, applied before the
//   guard so the ceiling always holds. Link: one curve gain per sample from
//   the larger channel, so a stereo image does not shift (default off, the
//   classic per-channel clipper).
// - Quality: Eco 2x, Standard 4x, High 8x, Off (index 3, the default: ADR-0011
//   amendment 3). Reconfigures. Latency is the oversampler's exact figure;
//   Off reports 0.
//
// Off mode and its limits. First-order ADAA (adaa.h, ADR-0357) of the plain
// curve would turn the linear region into a two-tap average (a 12 dB droop at
// 20 kHz), which is not transparent. So Off applies ADAA to the residual
// r(x) = f(x) - x only and adds the input back: below the knee r is zero and
// the output is the input bit for bit. The residual's half-sample smoothing
// is not compensated (no latency allowed), so the guard clamp does part of the
// work at a peak; Off aliases more than Eco, and is reported, not barred.
//
// Match and Delta (appended, both off): two ways to hear what the clipper
// does rather than how loud Input made it. Match takes the input gain back out
// after the guard (it only attenuates: Input is 0 dB or more). Delta plays
// what was removed, the input after Input and Output gain, delayed by the
// latency, less the clipped signal; Match applies to it too.
//
// Telemetry: meter "gr" is the deepest gain reduction in the block (dB,
// positive), measured as 20 log(|out| / |in * gain|) at the samples above the
// knee start; "out" is the output peak.
#pragma once

#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_clip();

namespace clip {
enum : std::uint32_t {
    kBypass = 0,
    kInput,
    kCeiling,
    kSoftness,
    kQuality,
    kLink,
    kOutput,
    kMatch,
    kDelta,
    kParamCount,
};
constexpr std::uint32_t kFactors[] = {2, 4, 8, 1};
// The knee reaches this far below the ceiling at 100 % softness (dB).
constexpr double kKneeDepthDb = 6.0;
constexpr std::uint32_t kMeterGr = 0, kMeterOut = 1;
}  // namespace clip

}  // namespace sonora::native
