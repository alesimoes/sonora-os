// SPDX-License-Identifier: GPL-3.0-or-later
//
// Chorus (ADR-0011 §6, N0): up to four voices, each a delay modulated by
// its own phase of one LFO (sine or triangle), read with third-order
// Lagrange interpolation; stereo spread offsets the right channel's phases;
// signed feedback; mix.
//
// Voicing (appended; absent from a saved session it is Classic, bit for bit
// the chorus that session was mixed with, which the golden files pin):
// - Classic: the right channel's phases are the left's plus up to half a
//   cycle. With 2 voices at 100 % spread, or 4 at 50 % and 100 %, that
//   offset is a whole number of voice spacings, so both sides hold the same
//   set of voices and the chorus is mono (measured correlation +1.00). The
//   wet carries the lows, and with the dry falling as Mix rises a bass note
//   can lose 14 to 27 dB.
// - Wide: the right channel's voices sit between the left's, half a voice
//   spacing away at 100 %, for any number of voices; the wet is high-passed
//   at Low cut, so the lows stay the dry signal's; the dry stays at unity
//   up to 50 % Mix (mix_law.h); and the wet is scaled by sqrt(1 - fb^2),
//   which takes back what the feedback comb adds to a broadband signal.
//
// J. Dattorro, "Effect Design Part 2: Delay-Line Modulation and Chorus",
// JAES 45(10), 1997; interpolation per T. I. Laakso et al., "Splitting the
// unit delay", IEEE SPM 13(1), 1996. No latency: the dry path is direct.
#pragma once

#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_chorus();
// The analytic response the editor draws: one period of the delay swing (response.h, ADR-0272).
const ResponseModel* chorus_response() noexcept;

namespace chorus {
// The depth parameter's top, in ms: the shape the editor draws is depth over this.
constexpr double kDepthMaxMs = 10.0;
enum : std::uint32_t {
    kBypass = 0,
    kRate,
    kDepth,
    kDelay,
    kVoices,
    kSpread,
    kFeedback,
    kShape,
    kMix,
    kVoicing,  // appended: indices and ids before it never move
    kLowCut,
    kParamCount,
};
enum : int { kClassic = 0, kWide = 1 };
// The right channel's phase offset, in cycles, at a spread of `percent`.
inline double right_offset(int voicing, int voices, double percent) noexcept {
    const double half_cycle = percent * 0.005;  // 100 % = half a cycle
    return voicing == kWide ? half_cycle / voices : half_cycle;
}
}  // namespace chorus

}  // namespace sonora::native
