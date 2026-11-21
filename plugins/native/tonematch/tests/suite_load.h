// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match's load-time checks (suite_load.cpp), run by suite.cpp.
#pragma once

#include "sonora/measure/measure.h"

namespace sonora::native::suites::tonematch_load {

// The "model_variant" control and the automatic fall back to the eco
// variant when the model is over class E.
void eco_fallback(measure::Suite& s);
// Both variants refused, an invalid file, a corrupt asset: the input
// passes and the held notice says why.
void refused(measure::Suite& s);
// From one model to another while the audio runs: no click, the new model
// exact afterwards.
void change_of_model(measure::Suite& s);

}  // namespace sonora::native::suites::tonematch_load
