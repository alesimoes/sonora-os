// SPDX-License-Identifier: GPL-3.0-or-later
//
// Stereo imager (ADR-0011 N0, plugins.stock): the stereo width set
// separately in three bands. Narrowing the lows keeps a bass and a kick
// centred and mono-safe for vinyl-style or club playback; widening the highs
// opens a room or an overhead pair without moving the body of the mix.
//
// The bands come from Linkwitz-Riley fourth-order crossovers (S. H.
// Linkwitz, "Active crossover networks for noncoincident drivers", JAES
// 24(1), 1976): low and high sections sum to an all-pass, so with every
// width at 100 % the processor is flat in magnitude and changes only phase.
// The low band passes through the upper crossover's all-pass too, so the
// three bands stay aligned. Width is mid/side scaling of the side signal
// (Blumlein, British Patent 394,325, 1931). No latency.
//
// Mono safe (appended; off, and absent from a saved session it is off, bit
// for bit the imager without it) limits the widening alone: a band is not
// taken past the width where its side is as loud as its mid, the point
// where its correlation falls to zero and its mono sum starts to cancel. A
// band whose source is already past that point is left as wide as it came,
// so nothing is ever narrowed below the source and a hard-panned or
// out-of-phase track is not muted.
//
// The meters read the output: correlation over 1 s, each band's width (100 %
// is a side as loud as the mid) and how much the sum to mono loses. A value
// outside a meter's declared range says there is nothing to read: silence,
// or one channel.
#pragma once

#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_imager();

namespace imager {
enum : std::uint32_t {
    kBypass = 0,
    kLowXover,
    kHighXover,
    kWidthLow,
    kWidthMid,
    kWidthHigh,
    kMonoSafe,  // appended: indices and ids before it never move
    kParamCount,
};
// Published for "nothing to read", each outside its meter's range.
constexpr float kNoCorrelation = 2.0f;
constexpr float kNoWidth = -1.0f;
constexpr float kNoMonoLoss = 1.0f;
}  // namespace imager

}  // namespace sonora::native
