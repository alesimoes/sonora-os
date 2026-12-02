// SPDX-License-Identifier: GPL-3.0-or-later
//
// The geometry of Sync Tracks' Apply (sync_plan.h): one region cut into
// the parts each stretch's offset gives it, and the parts of a playlist
// made to sit side by side. Pure; ids and names are sync_plan.cpp's.
#pragma once

#include <cstdint>
#include <vector>

#include "sonora/analyze/sync_tracks_report.h"
#include "sonora/model/model.h"

namespace sonora::ui_sync_tracks::detail {

struct UnitCuts {
    std::vector<std::int64_t> offsets;     // one per stretch
    std::vector<analyze::SyncJoin> joins;  // offsets.size() - 1, sorted
    std::int64_t min_piece = 0;
};

struct Piece {
    model::Frames lo = 0, hi = 0;  // final timeline
    std::int64_t offset = 0;
    std::size_t stretch = 0;
    std::size_t origin = 0;        // index of the region it came from
    std::size_t part = 0;          // 0 for the region's first part
    bool trimmed = false;          // its end was cut back to the next region's start
    model::Frames reach = 0;       // where its source ends on the final timeline (region end + offset)
};

// The parts of `r` (index `origin`), in timeline order. A shift that would
// put the region before frame 0 is reduced to -position (design 8.3);
// `clamped` is then set.
std::vector<Piece> cut_region(const model::Region& r, std::size_t origin, const UnitCuts& u, bool& clamped);

// Sorted by position. A part that would overlap the next one ends where the
// next one starts (only the edge-fragment rule can make them overlap), and
// a part before frame 0 starts at 0. False when a part would vanish.
// The post-apply invariant (owner, lvl2): regions in timeline order, none
// before frame 0, none empty, and no region's body running into the next
// one's. Joins are crossfades placed before the cut (Align::Pre), never two
// bodies summed. Returns how many places break it; the planner refuses a
// non-zero count.
std::size_t count_overlaps(const std::vector<model::Region>& regions);

bool settle(std::vector<Piece>& pieces);

// The region a part plays: `r` shifted and trimmed to the part. The fade-in
// stays on the first part and the fade-out on the last, each clipped to the
// part; a part trimmed against the next region keeps a fade-out of at
// least `min_fade` (design 8.2).
model::Region piece_region(const model::Region& r, const Piece& p, model::Frames min_fade);

}  // namespace sonora::ui_sync_tracks::detail
