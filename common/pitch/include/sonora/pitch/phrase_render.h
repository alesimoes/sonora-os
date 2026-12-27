// SPDX-License-Identifier: GPL-3.0-or-later
//
// A few seconds of the edit, rendered as the engine will render the whole
// (ADR-0398 section 5), so the editor can play it before Apply. Offline,
// allocates; never called on the audio thread.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sonora/pitch/analysis.h"
#include "sonora/pitch/contour_shifter.h"
#include "sonora/pitch/target_contour.h"
#include "sonora/pitch/time_map.h"

namespace sonora::pitch {

// `mono` is the analysed take. `target` null: the pitch as sung. Heard samples
// [from, to), with a few milliseconds of fade at each end, into `out`. False
// with `why` leaves `out` untouched.
bool render_phrase(const std::vector<float>& mono, const VoiceAnalysis& analysis,
                   const TargetContour* target, const TimeMap& map, uint64_t from, uint64_t to,
                   ContourShifter& shifter, std::vector<float>& out, std::string& why);

}  // namespace sonora::pitch
