// SPDX-License-Identifier: GPL-3.0-or-later
//
// The amp suite's checks of the heads (suite_heads.cpp, ADR-0417), run by
// suite.cpp.
#pragma once

#include "sonora/measure/measure.h"

namespace sonora::native::suites::amp_heads {

// The parameter table only grew: every id, range, default and choice a session
// from before the heads can hold is where it was.
void table_only_grew(measure::Suite& s);
// Every head, channel and switch position (ADR-0417 section 6): what needs no
// reference file. Each head's references are its own file's.
void heads_hold(measure::Suite& s);

}  // namespace sonora::native::suites::amp_heads
