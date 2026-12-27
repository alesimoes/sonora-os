// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tube suite's checks of the noise and hum controls' range
// (suite_levels.cpp), run by suite.cpp.
#pragma once

#include "sonora/measure/measure.h"

namespace sonora::native::suites::tube_levels {

// 100 % of either can be heard, and is the control's law over the modelled
// level at 10 % (tube.h).
void audible(measure::Suite& s);
// A step of either level reaches the output as a ramp.
void step_is_a_ramp(measure::Suite& s);

}  // namespace sonora::native::suites::tube_levels
