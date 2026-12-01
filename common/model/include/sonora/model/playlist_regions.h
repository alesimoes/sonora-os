// SPDX-License-Identifier: GPL-3.0-or-later
//
// Replace an audio playlist's regions and crossfades as a whole (ADR-0353
// Decision 5): its own header so operations.h does not grow.
#pragma once

#include <cstddef>
#include <vector>

#include "sonora/model/model.h"

namespace sonora::model {

// The most regions one SetPlaylistRegions carries, and so the most a
// playlist reaches through it; the decoder and apply() both refuse more.
// Crossfades are bounded by the same number.
constexpr std::size_t kMaxPlaylistRegions = 65536;

// Undoable; History restores the state itself (ADR-0009). Sync Tracks'
// edit is one of these per track, because hundreds of cuts do not fit a
// compound of Split, Move and SetCrossfade members (kMaxCompoundMembers).
// Audio playlists only. The result is checked as the session file is
// (playlist_problem): regions sorted, never overlapping, within their
// sources, one source entry per track channel, fades and gain lines valid,
// ids unique; crossfades sorted, joining butting regions with the handles
// they need. Each region id is one the playlist already holds or a fresh
// one (at or above next_id), and next_id moves past the largest fresh one.
// Fades are refused, never shortened: the planner sends what it means.
struct SetPlaylistRegions {
    Id playlist = 0;
    std::vector<Region> regions;         // sorted by position
    std::vector<Crossfade> crossfades;   // sorted by the left region's position
};

}  // namespace sonora::model
