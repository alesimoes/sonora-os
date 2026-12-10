// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// A clip gain line's level, as the engine plays it, for whoever reads or
// edits a line (the range clip gain planner, the interface's clip gain).
// Its own header so model.h does not grow.

#include <vector>

#include "sonora/model/model.h"

namespace sonora::model {

// The line's level in dB at source frame `src`: linear in amplitude between
// its points, held outside them, 0 dB with no line.
double gain_line_db_at(const std::vector<GainPoint>& line, Frames src);

}  // namespace sonora::model
