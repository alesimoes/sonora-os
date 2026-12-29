// SPDX-License-Identifier: GPL-3.0-or-later
//
// The amp suite's checks of a head with its cabinet (suite_rig.cpp, ADR-0417
// section 9), run by suite.cpp.
#pragma once

#include "sonora/measure/measure.h"

namespace sonora::native::suites::amp_rig {

// The capture and the older voices: the cabinet's parameters change nothing,
// bit for bit, and no curve is drawn.
void older_voices_have_no_cabinet(measure::Suite& s);
// Every head plays or says why; "cab" and the shape never move latency; reset
// gives the same output again.
void every_head_is_a_rig(measure::Suite& s);
// "cab" on equals "cab" off into AS Cab at the same choices.
void cabinet_is_as_cabs(measure::Suite& s);
// The speaker loads the power stage with "cab" off too.
void mic_and_cabinet_switch_off(measure::Suite& s);
void mic_and_cabinet_switch_off(measure::Suite& s);
void speaker_loads_the_head(measure::Suite& s);
// The panel's curve is the response of the cabinet that plays.
void curve_is_the_cabinet(measure::Suite& s);

}  // namespace sonora::native::suites::amp_rig
