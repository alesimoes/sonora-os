// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tuner suite's parts that live outside suite.cpp, by behaviour area
// (ADR-0360 section 7): each is called once from suites::tuner().
#pragma once

#include "sonora/measure/measure.h"

namespace sonora::native::suites {

// suite_release.cpp: the end of a corrected note is a landing, not a jump.
void tuner_release(measure::Suite& s);
// suite_follow.cpp: which period is believed and which note is held.
void tuner_follow(measure::Suite& s);

// suite_meters.cpp: what the panel is told of the pitch and the correction.
void tuner_meters(measure::Suite& s);

}  // namespace sonora::native::suites
