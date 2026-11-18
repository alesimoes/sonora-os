// SPDX-License-Identifier: GPL-3.0-or-later
//
// The clip boundaries Tab / Ctrl+Tab walk (ADR-0295): the start and the end
// of every clip on the main playlists given. Pure, no Qt type; the caller
// chooses which tracks look.
#pragma once

#include <optional>
#include <vector>

#include "sonora/model/model.h"

namespace sonora::ui {

// The nearest boundary strictly after / before `from`: standing on a boundary
// never returns it, so the key always advances. nullopt when there is none.
// Null playlists are skipped.
std::optional<model::Frames> clip_edge_after(const std::vector<const model::Playlist*>& lists,
                                             model::Frames from);
std::optional<model::Frames> clip_edge_before(const std::vector<const model::Playlist*>& lists,
                                              model::Frames from);

}  // namespace sonora::ui
