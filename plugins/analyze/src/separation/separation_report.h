// SPDX-License-Identifier: GPL-3.0-or-later
//
// The `separate` report (ADR-0328 §4): which path ran, the model and its
// licence state, the "NC model" label and `non_commercial_models_used` when
// a non_commercial model took part, the reason when `auto` fell back, and the
// stem files. Settings and paths, never audio.
#pragma once

#include <string>
#include <vector>

#include "separation_select.h"
#include "sonora/json/json.h"

namespace sonora::analyze {

// `files[i]` is the path written for `out.stems[i]`.
json::Value make_separation_report(const SeparationChoice& choice, const SeparationOutput& out,
                                   const std::vector<std::string>& files);

}  // namespace sonora::analyze
