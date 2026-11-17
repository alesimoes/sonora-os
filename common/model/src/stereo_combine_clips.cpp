// SPDX-License-Identifier: GPL-3.0-or-later
//
// Combine / Split (ADR-0279): the track and clip members of the Compound.
#include <algorithm>
#include <cstdio>
#include <map>
#include <utility>

#include "stereo_combine_detail.h"

namespace sonora::model::stereo_detail {

std::size_t Order::index_of(Id track) const {
    const auto it = std::find(ids.begin(), ids.end(), track);
    return static_cast<std::size_t>(it - ids.begin());
}

const TrackEdit* find_track(const Snapshot& s, Id track) {
    for (const auto& t : s.edit->tracks) {
        if (t->id == track) return t.get();
    }
    return nullptr;
}

const Playlist* active_playlist(const TrackEdit& t) {
    for (const auto& p : t.playlists) {
        if (p->id == t.active_playlist) return p.get();
    }
    return nullptr;
}

bool frozen(const TrackEdit& t) {
    const Playlist* p = active_playlist(t);
    return p != nullptr && p->freeze.has_value();
}

bool inactive_playlist_holds_clips(const TrackEdit& t) {
    for (const auto& p : t.playlists) {
        if (p->id != t.active_playlist && !p->regions.empty()) return true;
    }
    return false;
}

void add_track(Compound& c, IdCounter& ids, Order& order, std::size_t at, const std::string& name,
               std::uint16_t channels, const std::string& playlist_name, const TrackMix& mix,
               std::uint8_t colour, Id& track, Id& playlist) {
    AddTrack add;
    add.track = track = ids.take();
    add.playlist = playlist = ids.take();
    add.name = name;
    add.channels = channels;
    add.playlist_name = playlist_name;
    add.mix = mix;
    c.ops.emplace_back(std::move(add));
    order.ids.push_back(track);
    if (at + 1 < order.ids.size()) {
        order.ids.pop_back();
        order.ids.insert(order.ids.begin() + static_cast<std::ptrdiff_t>(at), track);
        c.ops.emplace_back(ReorderTracks{order.ids});
    }
    c.ops.emplace_back(SetTrackColour{track, colour});
}

void remove_track(Compound& c, Order& order, Id track) {
    c.ops.emplace_back(RemoveTrack{track});
    order.ids.erase(std::remove(order.ids.begin(), order.ids.end(), track), order.ids.end());
}

void place_clips(Compound& c, IdCounter& ids, Id playlist, const std::vector<Region>& regions,
                 const std::vector<Crossfade>& crossfades) {
    std::map<Id, Id> renamed;
    std::map<Id, std::vector<ClipGroupMember>> groups;
    for (const Region& r : regions) {
        PlaceRegion place;
        place.playlist = playlist;
        place.region = r;
        place.region.id = ids.take();
        // Groups are set once every member is on the playlist.
        place.region.clip_group = 0;
        place.region.loop = 0;
        renamed[r.id] = place.region.id;
        if (r.clip_group != 0) groups[r.clip_group].push_back({place.region.id, r.loop});
        c.ops.emplace_back(std::move(place));
    }
    for (const Crossfade& x : crossfades) {
        const auto l = renamed.find(x.left), r = renamed.find(x.right);
        if (l == renamed.end() || r == renamed.end()) continue;
        Crossfade moved = x;
        moved.left = l->second;
        moved.right = r->second;
        c.ops.emplace_back(SetCrossfade{playlist, moved});
    }
    for (auto& [group, members] : groups) {
        const auto named = renamed.find(group);
        const Id id = named != renamed.end() ? named->second : members.front().region;
        c.ops.emplace_back(SetClipGroup{playlist, id, std::move(members)});
    }
}

std::string db_text(float db) {
    char text[32];
    std::snprintf(text, sizeof text, "%+.1f dB", static_cast<double>(db));
    return text;
}

StereoPlan refuse(StereoRefusalCause cause, const std::string& text) {
    StereoPlan p;
    p.refused = true;
    p.refusal.cause = cause;
    p.refusal.text = text;
    return p;
}

}  // namespace sonora::model::stereo_detail
