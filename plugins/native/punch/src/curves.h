// SPDX-License-Identifier: GPL-3.0-or-later
//
// The static law of each ratio position (ADR-0409): a fixed threshold, a
// soft-knee width and a slope. Lower ratios have a lower threshold and a
// much wider knee, so they ease in; higher ones start later and turn sharply.
// Shared by the processor and the graph, so they cannot drift.
#pragma once

#include "sonora/native/punch.h"

namespace sonora::native::punch {

struct Curve {
    double threshold_db;
    double knee_db;
    double ratio;
};

const Curve& curve_of(int ratio_choice) noexcept;

}  // namespace sonora::native::punch
