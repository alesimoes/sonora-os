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

// Whether the confirmation ticks `t` by default. A track with plug-ins, or
// with its input monitored, may be a live input path the operator set up and
// has not recorded on yet: offered, unticked, so Return alone never takes it.
bool unused_track_ticked(const model::TrackEdit& t, const model::TrackMix* mix);

}  // namespace sonora::ui
