// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Sub: a sub-harmonic generator for bass and kick (plan native-sub).
//
// The input is band-limited to the Range (4th-order Butterworth high and
// low pass, matched design: M. Vicanek, "Matched Second Order Digital
// Filters", 2016). The period of the band's fundamental comes from
// interpolated zero crossings with hysteresis; a sine oscillator runs at
// half that frequency, phase-locked to every second crossing, scaled by the
// band's amplitude (compensated for the band-pass's own gain at the tracked
// frequency) times Amount, low-passed (4th order) and added to the untouched
// dry signal. A stereo instance tracks L+R and adds the same sub to both.
//
// Kick mode (appended; Bass is the default, so old sessions are unchanged): a
// zero-crossing tracker needs two or three periods of a steady note, which a
// kick's falling, short body never gives (measured: +1.5 dB at 20-60 Hz).
// Instead each hit in the 30-150 Hz band starts a sine at Kick tune that
// takes the hit's peak level and dies away to -60 dB in Kick decay
// (src/kick.h). Range is not used there.
//
// Latency is 0 at every setting: the tracker is causal and the dry path is
// never filtered. Below -70 dBFS of band amplitude, or with no lock, the sub
// fades out over 20 ms and holds at exact zero.
#pragma once

#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_sub();

namespace sub {
enum : std::uint32_t {
    kBypass = 0,
    kAmount,
    kRange,
    kLowpass,
    kMix,
    kListen,
    kMode,
    kKickFreq,
    kKickDecay,
    kParamCount,
};
}  // namespace sub

}  // namespace sonora::native
