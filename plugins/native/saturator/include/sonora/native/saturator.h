// SPDX-License-Identifier: GPL-3.0-or-later
//
// Saturator and exciter (ADR-0011 §6, the core stock set): an oversampled
// static waveshaper with drive, tone, mix and output. It is the clean,
// character-free end of the distortion family: the curve is a stated
// function (tests/suite.cpp measures the output's harmonics against that
// function's own Fourier series), where Tube and Tape model a circuit and
// a medium.
//
//   input -> [exciter: split highs] -> drive -> oversampler up
//         -> curve -> DC blocker -> oversampler down -> 1/drive
//         -> tone -> mix with the (latency-matched) dry -> output
//
// What the parameters mean:
// - Drive: 0 to 36 dB ahead of the curve, divided out again after it, so
//   the small-signal gain is unity at every drive and drive only moves
//   where the curve bends. A loud signal therefore comes out quieter as
//   drive rises (it clips at 1 / drive): Level match is what undoes that.
// - Level match: the wet signal is brought back to the level its input has, as
//   measured (common/dsp level_match.h) and never over the input's peak, so
//   drive thickens and does not turn the track down. In exciter mode it sets
//   how loud the added harmonics are: what the curve makes of the highs, less
//   the highs themselves, at kExciterAimDb + drive / 2 under them. Without it
//   they are divided by drive and lie some 85 dB down at the default drive.
//   Off by default, so a session that never heard of it plays as it did; a new
//   insert starts with it on (common/model insert_start.h).
// - Shape: soft (tanh, odd harmonics, smooth), warm (tanh around a bias of
//   0.25, so the even harmonics lead at low level; its DC is removed), hard
//   (u - u^3/3 up to 1, flat beyond: the strongest high harmonics).
// - Mode: saturate (the whole signal goes through the curve) or exciter
//   (only the part above Focus does, and the result replaces that part:
//   below Focus the signal is untouched, and at small signals the whole
//   processor is the identity).
// - Focus: the exciter's split frequency, a pair of one-pole high-passes
//   (12 dB per octave). Unused in saturate mode.
// - Tone: a shelf on what the curve adds (the whole wet signal in saturate
//   mode): +-12 dB above 1.2 kHz, flat below, first order.
// - Mix: dry to wet in saturate mode; the amount of the exciter's added
//   part in exciter mode.
// - Quality: the oversampling of the curve (2x, 4x, 8x), with its
//   latency; "off" (the default, index 3 so saved sessions keep their
//   index) runs at the session rate with no latency and aliases more than
//   eco. Reconfigures.
#pragma once

#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_saturator();

// The analytic response the editor draws: the static transfer curve and the
// harmonics 2 to 8 (response.h, ADR-0272).
const ResponseModel* saturator_response() noexcept;

namespace saturator {
enum : std::uint32_t {
    kBypass = 0,
    kDrive,
    kShape,
    kMode,
    kFocus,
    kTone,
    kMix,
    kOutput,
    kQuality,
    kLevelMatch,
    kParamCount,
};
constexpr std::uint32_t kFactors[] = {2, 4, 8, 1};
// The tone shelf's corner, and the warm curve's bias: shared with the suite,
// which computes the expected response and harmonics from them.
constexpr double kToneHz = 1200.0;
constexpr double kWarmBias = 0.25;
// The exciter's harmonics under the highs they are made from, at drive 0 dB.
constexpr double kExciterAimDb = -18.0;
// The DC blocker after the curve (Hz).
constexpr double kDcHz = 5.0;
}  // namespace saturator

}  // namespace sonora::native
