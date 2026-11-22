// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match Drum's Shape and load-time checks (suite_shape.cpp,
// suite_load.cpp), run by suite.cpp.
#pragma once

#include "sonora/measure/measure.h"

namespace sonora::native::suites {

namespace tonematch_drum_shape {
// Each Shape stage against its design or its one-factor effect, the
// amount control, and the trim EQ against its analog targets.
void run(measure::Suite& s);
}  // namespace tonematch_drum_shape

namespace tonematch_drum_load {
// "timbre_variant" eco, and the automatic fall back to the eco variant
// when the feather model is over class E.
void eco_fallback(measure::Suite& s);
// Both variants refused, Timbre off, an invalid file: the input passes
// and the held notice says why.
void refused(measure::Suite& s);
// From one model to another while the audio runs: no click, the new model
// exact afterwards.
void change_of_model(measure::Suite& s);
}  // namespace tonematch_drum_load

}  // namespace sonora::native::suites
