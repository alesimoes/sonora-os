// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/model/groups.h"

#include <algorithm>

namespace sonora::model {

namespace {

bool holds(const Group& g, Id track) {
    return std::find(g.members.begin(), g.members.end(), track) != g.members.end();
}

bool links(const Group& g, Id track, std::uint8_t attr) {
    return g.active && (g.attrs & attr) != 0 && holds(g, track);
}

}  // namespace

std::vector<Id> linking_groups(const EditState& e, Id track, std::uint8_t attr) {
    std::vector<Id> out;
    for (const Group& g : e.groups) {
        if (links(g, track, attr)) out.push_back(g.id);
    }
    return out;
}

std::vector<Id> group_peers(const EditState& e, Id track, std::uint8_t attr) {
    std::vector<Id> out;
    // Walking the tracks, not the groups, gives session order and the
    // dedup at once.
    for (const auto& t : e.tracks) {
        if (t->id == track) continue;
        const bool reached = std::any_of(e.groups.begin(), e.groups.end(), [&](const Group& g) {
            return links(g, track, attr) && holds(g, t->id);
        });
        if (reached) out.push_back(t->id);
    }
    return out;
}

VolumeMode peer_volume_mode(const EditState& e, Id leader, Id peer) {
    for (const Group& g : e.groups) {
        if (links(g, leader, kGroupVolume) && holds(g, peer) && !g.relative) {
            return VolumeMode::Absolute;
        }
    }
    return VolumeMode::Relative;
}

float group_follow_gain(VolumeMode mode, float peer_db, float from_db, float to_db) {
    const float target = mode == VolumeMode::Relative ? peer_db + (to_db - from_db) : to_db;
    return std::clamp(target, kMinGainDb, kMaxGainDb);
}

std::vector<TrackMix> group_follow(const Snapshot& s, const TrackMix& changed) {
    std::vector<TrackMix> out;
    const TrackMix* was = s.mix.find(changed.track);
    if (was == nullptr) return out;
    const EditState& e = *s.edit;
    const auto follow = [&](std::uint8_t attr, auto&& apply) {
        for (const Id peer : group_peers(e, changed.track, attr)) {
            const TrackMix* cur = s.mix.find(peer);
            if (cur == nullptr) continue;
            auto at = std::find_if(out.begin(), out.end(),
                                   [&](const TrackMix& m) { return m.track == peer; });
            if (at == out.end()) {
                out.push_back(*cur);
                at = out.end() - 1;
            }
            apply(*at);
        }
    };
    if (changed.gain_db != was->gain_db) {
        follow(kGroupVolume, [&](TrackMix& m) {
            m.gain_db = group_follow_gain(peer_volume_mode(e, changed.track, m.track), m.gain_db,
                                          was->gain_db, changed.gain_db);
        });
    }
    if (changed.mute != was->mute) {
        follow(kGroupMute, [&](TrackMix& m) { m.mute = changed.mute; });
    }
    if (changed.solo != was->solo) {
        follow(kGroupSolo, [&](TrackMix& m) { m.solo = changed.solo; });
    }
    out.erase(std::remove_if(out.begin(), out.end(),
                             [&](const TrackMix& m) { return m == *s.mix.find(m.track); }),
              out.end());
    // Volume, mute and solo may reach different peers; one order for all
    // keeps two replicas' Compounds byte-identical (ADR-0287 rule 3).
    const auto position = [&](Id id) {
        const auto at = std::find_if(e.tracks.begin(), e.tracks.end(),
                                     [&](const auto& t) { return t->id == id; });
        return at - e.tracks.begin();
    };
    std::stable_sort(out.begin(), out.end(), [&](const TrackMix& a, const TrackMix& b) {
        return position(a.track) < position(b.track);
    });
    return out;
}

std::vector<int> group_positions(const EditState& e, const Group& g) {
    std::vector<int> out;
    for (std::size_t i = 0; i < e.tracks.size(); ++i) {
        if (holds(g, e.tracks[i]->id)) out.push_back(static_cast<int>(i));
    }
    return out;
}

}  // namespace sonora::model
