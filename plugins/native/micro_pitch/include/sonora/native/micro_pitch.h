// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Micro Pitch (ADR-0407): two copies of the source, one a few cents up and
// one a few cents down, each after its own short delay, placed left and right.
//
// - Detune: a delay line read at the shifted rate, with correlation-aligned
//   splices (src/splice_voice.h).
// - Doubler: no splices; each copy's delay wanders on two slow sines, so its
//   pitch and time drift as a second take's would. Detune sets the peak
//   drift in cents.
// - Mono safety: the copies' middle is removed by that amount and their
//   difference kept, so at 100 % the mono sum of the output is the dry
//   signal alone and nothing combs or cancels in mono.
// - Low cut: on the copies only, so the low end stays the dry signal's.
//
// The copies are fed from (L + R) / 2; the dry stays stereo. No latency: the
// dry path is direct, and the delays are the effect.
#pragma once

#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_micro_pitch();

namespace micro_pitch {
enum : std::uint32_t {
    kBypass = 0,
    kMode,
    kDetuneA,  // the copy shifted up
    kDetuneB,  // the copy shifted down
    kDelayA,   // average delay of each copy
    kDelayB,
    kWidth,
    kMonoSafety,
    kLowCutOn,
    kLowCut,
    kMix,
    kParamCount,
};
enum : int { kDetune = 0, kDoubler = 1 };
}  // namespace micro_pitch

}  // namespace sonora::native
