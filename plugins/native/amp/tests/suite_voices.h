// SPDX-License-Identifier: GPL-3.0-or-later
//
// The amp suite's checks of the circuit voices (suite_voices.cpp, ADR-0392),
// run by suite.cpp.
#pragma once

#include "sonora/measure/measure.h"

namespace sonora::native::suites::amp_voices {

// The plugin's defaults, and a state saved before "voice", play the capture
// with the controls the capture does not have moved anywhere: bit for bit.
void old_sessions(measure::Suite& s);
// Every voice, at every rate: silence for silence, finite at full tilt,
// stereo kept apart, the same whatever the host's block, and after reset().
void sound_every_voice(measure::Suite& s);
// The dry path lines up with the reported latency, and a voice's own sound
// arrives with it.
void voice_latency(measure::Suite& s);
// Gain distorts, the tone controls and the gate do what they say, the voices
// are as loud as each other, and full gain does not alias past the bar.
void voice_controls(measure::Suite& s);
// A capture loaded while a voice plays is kept, and plays afterwards.
void capture_kept(measure::Suite& s);

}  // namespace sonora::native::suites::amp_voices
