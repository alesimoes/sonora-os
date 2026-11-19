// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which tracks a Track command acts on. One rule for every command that the
// Track menu offers on a selection, so none of them reads the selection its
// own way.
#pragma once

#include <vector>

#include "sonora/command.h"

namespace sonora::ui {

// No explicit target, or a target inside the selection: the selection, in
// ascending order and possibly not one run. A target outside it: that track
// alone. Empty only when nothing is selected and no target was given.
std::vector<int> targets_for(const CommandContext& ctx, const std::vector<int>& selection);

}  // namespace sonora::ui
