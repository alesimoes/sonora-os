// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks' Apply (ADR-0353 Decision 4): a report and the session as it
// is now become one Compound labelled "Sync Tracks", with one
// SetPlaylistRegions per member track of each applied unit. One Undo takes
// it all back, and one Redo puts it all back.
//
// A region R gives, for each stretch k of its unit, the part of R shifted
// by the stretch's offset and clipped to [J_(k-1), J_k), the joins as they
// will sound. A part shorter than `min_piece` at R's edge is not cut off:
// it keeps its neighbour's offset. The first part keeps R's id, name, fade
// in and clip group. The others take fresh ids and the names "R.2", "R.3",
// and so on. Butting parts at a join get the report's crossfade, shortened
// to the handles. A crossfade the session already had between two regions
// is kept while they still butt.
//
// Refused by name, with nothing applied: a track the session no longer
// has, a playlist that changed since the analysis (fingerprint), a track
// past kMaxPlaylistRegions, more tracks than one Compound holds, and an
// edit whose encoding would pass the wire's message cap.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "sonora/analyze/sync_tracks_report.h"
#include "sonora/model/model.h"
#include "sonora/model/operations.h"

namespace sonora::ui_sync_tracks {

constexpr const char* kSyncApplyLabel = "Sync Tracks";

struct TrackPlanStat {
    model::Id track = 0;
    std::string name;
    std::size_t regions_before = 0;
    std::size_t regions_after = 0;
    std::size_t cuts = 0;        // new pieces made by cutting
    std::size_t crossfades = 0;  // at the joins
    std::size_t bare_joins = 0;  // joins with too little handle for a crossfade, faded both sides instead
    bool clamped = false;        // a piece's head was trimmed so no audio starts before frame 0
    std::size_t alternate_playlists = 0;  // not synced (design 8.4)
};

struct SyncPlan {
    model::Compound compound;
    std::vector<TrackPlanStat> tracks;
    std::size_t encoded_bytes = 0;
    std::vector<std::string> notes;
};

struct SyncPlanLimits {
    std::size_t max_regions = 0;        // 0: model::kMaxPlaylistRegions
    std::size_t max_members = 0;        // 0: model::kMaxCompoundMembers
    std::size_t max_encoded_bytes = 0;  // 0: no check (the caller passes the wire's cap)
};

// A digest of the active playlists' regions (ids, positions, lengths,
// source offsets) of `tracks`, taken at analysis and checked at Apply.
std::uint64_t playlists_fingerprint(const model::Snapshot& s, const std::vector<std::uint64_t>& tracks);

// Every track of every applied unit, in report order.
std::vector<std::uint64_t> applied_tracks(const analyze::SyncReport& r);

// `fingerprint` 0 skips the staleness check. `reserve_id` hands strictly
// increasing ids from the snapshot's next_id. False with `why` in the
// operator's words.
bool build_sync_plan(const analyze::SyncReport& report, const model::Snapshot& s, std::uint64_t fingerprint,
                     const std::function<model::Id()>& reserve_id, const SyncPlanLimits& limits, SyncPlan& out,
                     std::string& why);

}  // namespace sonora::ui_sync_tracks
