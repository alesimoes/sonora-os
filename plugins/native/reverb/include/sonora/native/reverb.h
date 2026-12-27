// SPDX-License-Identifier: GPL-3.0-or-later
//
// Reverb (ADR-0011 §6, N2): an algorithmic reverberator on the FDN core of
// common/dsp (fdn.h), for a send or an insert.
//
//   input -> pre-delay -> 4 series Schroeder allpasses (diffusion)
//         -> 16-line FDN, Hadamard matrix, three-band T60 per line
//         -> spread (stereo only: two allpasses per output, of different
//            lengths on each side, and early reflections that keep the
//            side the input came from)
//         -> width (mid/side) -> low cut, high cut -> mix with the dry
//
// What the parameters mean, measured by tests/suite.cpp:
// - Pre-delay: the first wet sample arrives exactly this long after the
//   dry one, at every size and rate. The reverb reports no latency: the
//   dry path is direct and the wet path is the effect, as with the delay.
// - Decay: the reverberation time T60 in the mid band, as ISO 3382-1
//   measures it (T30 from Schroeder backward integration, per octave
//   band). Low and high decay are multiples of it below and above their
//   crossovers (Jot and Chaigne, AES 1991); the decay does not change with
//   size, because each line's absorption follows its own length.
// - Size: the lines' lengths (25 to 83 ms at 100 %, 15 % of that at 0 %),
//   so the echo spacing and the modal density, not the decay.
// - Freeze: decay to infinity and the input shut, over 50 ms. The network
//   is lossless then (Schlecht and Habets, IEEE TSP 2017), so the tail
//   holds without growing.
//
// - Spread: the network's two outputs carry the same echoes at the same
//   instants, differing in polarity only, and each input feeds every line
//   alike, so a source panned left rings exactly as one panned right. The
//   spread stage gives the sides different arrival times and answers each
//   input first on its own side. 0 % is the network alone (the sound
//   before the stage existed, which the golden files pin); 100 % is the
//   default. The mono build has no spread.
// - Early: the level of the early reflections, 100 % as they were built.
// - Early pattern: "fixed" is seven taps of the undiffused input at times
//   that never change, the port default because sessions saved without the
//   parameter sound that way (ADR-0388). "follows size" takes them from the
//   diffused input and scales their times with the network's lines: a
//   cluster, not the same comb on every instrument at every size. New
//   inserts start on it.
//
// Size and pre-delay are not ramped: a change crossfades the old and the
// new taps over 30 ms (raised cosine), like the delay's times, so neither
// a pitch sweep nor a click is heard. Everything else is smoothed.
//
// - Space (appended; absent from a saved session it is Classic, all of the
//   above, bit for bit the reverb that session was mixed with). Plate,
//   Chamber, Room and Hall replace everything between the input and the
//   width (src/space_stage.h) by a network that keeps the input's side and
//   whose lines move, behind each space's own first reflections. In them:
//   Size sets the reflections' times and the start of the late sound as
//   well as the lines; Spread is how much of the input's side goes in (0 %:
//   the pan makes no difference to the reverb); the wet starts with the
//   first reflection after the pre-delay, on the pre-delay itself only for
//   the plate; the dry stays at unity up to 50 % Mix (mix_law.h); and the
//   mono build runs the same network, summed.
// - Motion (spaces only): how far the lines swing, up to 0.8 ms at 100 %.
//   It is what takes the metallic ring off the tail; at 0 % the lines stand
//   still. Freeze stills them, so a frozen tail holds its level.
//
// Early reflections and Early pattern belong to Classic; the spaces have
// their own reflections.
//
// Not yet (ADR-0011 N2 follow-ups, planning/BACKLOG.md): calibration
// against measured rooms.
#pragma once

#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_reverb();

// The analytic response the editor draws: the decay of the tail over time
// from the three-band reverberation time (response.h, ADR-0272).
const ResponseModel* reverb_response() noexcept;

namespace reverb {
enum : std::uint32_t {
    kBypass = 0,
    kPredelay,
    kDecay,
    kSize,
    kDiffusion,
    kLowRatio,
    kLowFreq,
    kHighRatio,
    kHighFreq,
    kLowCut,
    kHighCut,
    kWidth,
    kFreeze,
    kMix,
    kSpread,  // appended: indices and ids before it never move
    kEarly,
    kEarlyPattern,
    kSpace,
    kMotion,
    kParamCount,
};
enum EarlyPattern : std::uint32_t { kEarlyFixed = 0, kEarlyFollowsSize, kEarlyPatternCount };
enum : int { kClassic = 0, kPlate, kChamber, kRoom, kHall };
constexpr double kMaxPredelayMs = 250.0;
// The allpass coefficient at 0 % and 100 % diffusion. Never 0: at g = 0 a
// Schroeder allpass is a plain delay, which would move the onset.
constexpr double kMinDiffusion = 0.1;
constexpr double kMaxDiffusion = 0.7;
}  // namespace reverb

}  // namespace sonora::native
