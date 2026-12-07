// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which tracks Remove Unused Tracks offers (ADR-0358 §5): no clip in any
// playlist, not record armed, no send and no automation. No disk effect: the
// delete is the ordinary undoable one.
#pragma once

#include <vector>

#include "sonora/model/model.h"

namespace sonora::ui {

// Rows of `edit`, ascending. `armed` is by row; a row past it is not armed.
std::vector<int> unused_track_rows(const model::EditState& edit, const std::vector<bool>& armed);

}  // namespace sonora::ui
