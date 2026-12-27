// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "sonora/measure/measure.h"

namespace sonora::native::suites {

// The selectors while audio runs, and the mid rack (ADR-0390).
void passiveeq_mid_checks(measure::Suite& s);

}  // namespace sonora::native::suites
