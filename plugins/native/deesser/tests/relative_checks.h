// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "sonora/measure/measure.h"

namespace sonora::native::suites {

// Relative detection, the shelf, listen removed and the meters (ADR-0390).
void deesser_relative_checks(measure::Suite& s);
// What a new insert opens with (ui/qt insert_start_values.cpp).
measure::Config deesser_start_config();

}  // namespace sonora::native::suites
