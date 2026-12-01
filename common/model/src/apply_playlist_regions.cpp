// SPDX-License-Identifier: GPL-3.0-or-later
//
// apply() for SetPlaylistRegions (ADR-0353 Decision 5): an audio playlist's
// regions and crossfades replaced as a whole, Sync Tracks' edit.
#include <unordered_set>

#include "apply_detail.h"

namespace sonora::model::apply_detail {

namespace {

std::string count(std::size_t n) { return str(static_cast<std::uint64_t>(n)); }

}  // namespace

bool Applier::operator()(const SetPlaylistRegions& op) {
    if (op.regions.size() > kMaxPlaylistRegions || op.crossfades.size() > kMaxPlaylistRegions) {
        return fail("a playlist takes at most " + count(kMaxPlaylistRegions) +
                    " regions and crossfades; this one has " + count(op.regions.size()) +
                    " and " + count(op.crossfades.size()));
    }
    if (!not_midi(op.playlist, "only an audio playlist's regions are replaced")) return false;
    Located at;
    if (!locate_playlist(*before_.edit, op.playlist, at)) {
        return fail("playlist " + str(op.playlist) + " does not exist");
    }
    const Playlist& old = *before_.edit->tracks[at.track]->playlists[at.playlist];
    std::unordered_set<Id> held;
    held.reserve(old.regions.size());
    for (const Region& r : old.regions) held.insert(r.id);
    // Ids are unique in the session because a new one is at least next_id;
    // one the playlist already holds is the same region edited.
    Id top = 0;
    for (std::size_t i = 0; i < op.regions.size(); ++i) {
        const Id id = op.regions[i].id;
        if (held.count(id) != 0) continue;
        if (!fresh(id)) {
            return refuse_playlist(op.playlist, error_ + "; it is not on this playlist either",
                                   "regions[" + count(i) + "]");
        }
        top = std::max(top, id);
    }
    // The whole check of the session file, once, on the result: every region
    // and crossfade is new to it, so a range-local check would cover all.
    Playlist made;
    made.id = old.id;
    made.name = old.name;
    made.regions = op.regions;
    made.crossfades = op.crossfades;
    std::string where;
    const std::string why = detail::playlist_problem(
        made, *before_.sources, before_.edit->tracks[at.track]->channels, where);
    if (!why.empty()) return refuse_playlist(op.playlist, why, where);

    const bool ok = edit_playlist(op.playlist, [&](Playlist& p, std::uint16_t) {
        p.regions = made.regions;
        p.crossfades = made.crossfades;
        // Nothing for edit_playlist to re-check: playlist_problem passed above.
        return true;
    });
    if (ok && top != 0) after_.next_id = top + 1;
    return ok;
}

}  // namespace sonora::model::apply_detail
