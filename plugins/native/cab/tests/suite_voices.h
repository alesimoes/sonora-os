// SPDX-License-Identifier: GPL-3.0-or-later
//
// The cab suite's checks of the computed cabinets and the cuts
// (suite_voices.cpp, ADR-0392), run by suite.cpp.
#pragma once

#include "sonora/measure/measure.h"

namespace sonora::native::suites::cab_voices {

// The defaults, and a state saved before "cabinet", are what the plug-in
// did: the built-in response or the loaded one, bit for bit.
void old_sessions(measure::Suite& s);
// Every cabinet, microphone and position: its level, a speaker's band, no
// latency, the same shape at every session rate, and no two alike.
void every_cabinet(measure::Suite& s);
// The cuts' corners, and no click as they come in and go out.
void cuts(measure::Suite& s);
// A response loaded while a computed cabinet plays is kept for Own.
void response_kept(measure::Suite& s);
// The close microphone's bass rise is a cone's, not a point source's, and
// falls with distance; a shape's response is the curve drawn for it.
void shapes(measure::Suite& s);

}  // namespace sonora::native::suites::cab_voices
