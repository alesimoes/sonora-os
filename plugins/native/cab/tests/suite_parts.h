// SPDX-License-Identifier: GPL-3.0-or-later
//
// The cab suite's checks of the cabinets made of parts (suite_parts.cpp,
// ADR-0417 section 5), run by suite.cpp.
#pragma once

#include "sonora/measure/measure.h"

namespace sonora::native::suites::cab_parts {

// Every shape, speaker, microphone and place gives a finite curve at its
// level; a choice that is no shape gives none.
void every_setup(measure::Suite& s);
// Out from the cap the top falls; back from the grille the bass of a
// directional microphone falls.
void moving_the_microphone(measure::Suite& s);
// The curve the panel draws is the transform of the response convolved.
void curve_is_the_response(measure::Suite& s);

}  // namespace sonora::native::suites::cab_parts
