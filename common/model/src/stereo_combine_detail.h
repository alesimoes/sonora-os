// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Shared by the Combine / Split planner's files (ADR-0279): the pieces of
// the Compound that copy a track's clips and its strip onto a new track.

#include <cstddef>
#include <string>
#include <vector>

#include "sonora/model/stereo_combine.h"

namespace sonora::model::stereo_detail {

// Ids handed out in member order, as a Compound needs them.
struct IdCounter {
    Id next = 1;
    Id take() { return next++; }
};

// The display order as the members applied so far leave it.
struct Order {
    std::vector<Id> ids;
    std::size_t index_of(Id track) const;
};

const TrackEdit* find_track(const Snapshot& s, Id track);
const Playlist* active_playlist(const TrackEdit& t);
bool frozen(const TrackEdit& t);
bool inactive_playlist_holds_clips(const TrackEdit& t);

// AddTrack of `channels` named `name`, placed at `at` in the display order
// with a ReorderTracks, coloured as `colour`.
void add_track(Compound& c, IdCounter& ids, Order& order, std::size_t at, const std::string& name,
               std::uint16_t channels, const std::string& playlist_name, const TrackMix& mix,
               std::uint8_t colour, Id& track, Id& playlist);
void remove_track(Compound& c, Order& order, Id track);

// Places `regions` (sorted by position, each already with the new track's
// channels) on `playlist` with fresh ids, then the crossfades and the clip
// groups that joined them, renamed to the new ids.
void place_clips(Compound& c, IdCounter& ids, Id playlist, const std::vector<Region>& regions,
                 const std::vector<Crossfade>& crossfades);

// `from`'s inserts (with their values), sends, output and automation onto
// `to`, the pan lanes left out (pan becomes the new track's own). What was
// left out is added to `dropped` once, as "pan automation".
void copy_strip(Compound& c, IdCounter& ids, const Snapshot& s, const TrackEdit& from, Id to,
                std::vector<std::string>& dropped);

// The VCAs, folders and groups holding `old` hold `replacements` instead,
// less `gone`. A group left with fewer than two members is not set: it goes
// with the removal, and is listed in `dropped`.
void carry_memberships(Compound& c, const EditState& e, Id old, const std::vector<Id>& replacements,
                       Id gone, std::vector<std::string>& dropped);

std::string db_text(float db);
StereoPlan refuse(StereoRefusalCause cause, const std::string& text);

}  // namespace sonora::model::stereo_detail
