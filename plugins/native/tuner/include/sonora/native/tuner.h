// SPDX-License-Identifier: GPL-3.0-or-later
//
// Vocal tuner (ADR-0011 §6, the AI stack's real-time half): classical pitch
// detection and pitch shifting, snapped to a key. Nothing in it is learned.
// The key and scale are parameters; the session's key reaches them as
// ordinary parameter automation (ADR-0011 §4), never as hidden processing.
//
//   input -> mono sum -> YIN detector (tuner_pitch.h)
//         -> the period that is believed, the note that is held
//            (tuner_follow.h) -> correction in cents, eased by Speed
//   input -> PSOLA shifter at the eased ratio -> output (latency-matched)
//
// It is a tracking and monitoring aid (ADR-0360 section 1): causal, a few
// tens of milliseconds of look-back. What is saved in tune comes from the
// offline editor.
//
// What the parameters mean:
// - Key and Scale: the notes the voice is pulled to. Chromatic pulls to the
//   nearest semitone. The note follows the centre of the pitch, not its
//   vibrato, and is kept until that centre is clearly nearer another; a
//   step of one semitone is therefore followed about 0.15 s late, a leap
//   of more than that within two frames.
// - Speed: the time constant of the correction in milliseconds. 0 is hard
//   (the pitch is placed on the note as soon as it is heard); a few hundred
//   leaves the singer's own glides and vibrato mostly alone.
// - Amount: how much of the distance to the note is corrected (100 %: all).
// - Range: the lowest and highest pitch it looks for. It sets the shifter's
//   grain reach and therefore the latency (reconfigures): a lower range
//   costs more latency. Low 65-500 Hz, medium 100-800 Hz, high 160-1100 Hz.
// - Reference: the pitch of A4 the notes are measured from.
//
// One detector hears the sum of both channels: it is for one voice. Two
// notes at once, or a different one on each side, have no single answer.
//
// The meters say what it does: the pitch heard and the note it is pulled
// to, as MIDI numbers against Reference (57.30 is 30 cents over A3), and
// the correction applied, in cents. kNoNote where no voice is followed.
//
// Where the input has no pitch (breath, consonants, silence), the shifter
// is not engaged: the output is the input delayed by exactly the latency.
// Where it has, the delay of a corrected voice wanders within one period of
// the latency (the grains are taken from the voice's own pitch cycles);
// with Amount at 0 it is exactly the latency. After a corrected note the
// correction eases out first and the delay then walks back to the latency
// (within 250 periods), instead of jumping there.
#pragma once

#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_tuner();

namespace tuner {
enum : std::uint32_t {
    kBypass = 0,
    kKey,
    kScale,
    kSpeed,
    kAmount,
    kRange,
    kReference,
    kParamCount,
};
// Published as the pitch heard and the target while there is none.
constexpr float kNoNote = -1.0f;
// Range -> lowest and highest pitch searched (Hz).
constexpr double kRangeMinHz[] = {65.0, 100.0, 160.0};
constexpr double kRangeMaxHz[] = {500.0, 800.0, 1100.0};
// Semitones the chooser keeps the previous note over a nearer one.
constexpr double kHysteresisSemitones = 0.3;
// The detector's result is acted on after this many voiced frames in a row
// (a false positive on noise is isolated), and a lost pitch is held for
// kHoldSeconds before the correction is released over kReleaseSeconds.
constexpr int kConfirmFrames = 2;
constexpr double kHoldSeconds = 0.06;
constexpr double kReleaseSeconds = 0.03;
// A released correction under this is none (cents): the shifter stays
// aligned to the voice until then.
constexpr double kReleasedCents = 1.0;
// The most the correction ever moves a note (cents).
constexpr double kMaxCents = 600.0;
}  // namespace tuner

}  // namespace sonora::native
