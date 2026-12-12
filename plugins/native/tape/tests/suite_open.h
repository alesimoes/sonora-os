// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Open voicing's checks (ADR-0369), in suite_open.cpp, called by suite.cpp
// beside the Classic checks it keeps (the processor's own, bit for bit).
#pragma once

#include "sonora/measure/measure.h"

namespace sonora::native::suites {

// Harmonic levels, flat top, crossover, peak and DC, aliasing at the
// default quality, the processor against its 512-substep reference, the
// golden render, a saved state without the parameter, and the latency of
// every Open configuration. Bars in quality.json under "open".
void open_voicing(measure::Suite& s);

// The Open golden render's configuration (the Classic one is
// tape_golden_config()).
measure::Config tape_open_golden_config();

}  // namespace sonora::native::suites
