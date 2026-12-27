// SPDX-License-Identifier: GPL-3.0-or-later
//
// The amp suite's checks of the plugin's amp, make_amp_plugin()
// (suite_builtin.cpp), run by suite.cpp.
#pragma once

#include "sonora/measure/measure.h"

namespace sonora::native::suites::amp_builtin {

// The compiled-in capture is the manifest's file; the plugin's amp plays it
// with nothing loaded (the output is not the input), gives silence for
// silence, and its input gain acts.
void plays_by_default(measure::Suite& s);
// A file in the slot replaces it and sounds as it does in an amp with
// nothing built in; an empty path brings the built-in capture back.
void a_file_replaces_it(measure::Suite& s);
// Over class E: the input passes, the notice says why, the next prepare()
// tries again.
void refused_and_tried_again(measure::Suite& s);

}  // namespace sonora::native::suites::amp_builtin
