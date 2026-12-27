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

namespace {

bool reaches(const EditState& e, Id leader, Id peer, std::uint8_t attr) {
    return std::any_of(e.groups.begin(), e.groups.end(), [&](const Group& g) {
        return links(g, leader, attr) && holds(g, peer);
    });
}

// Applies to `m` (the mix of `peer`) what the leader's change `was` -> `now`
// carries over its groups. False when nothing differs.
template <typename Leader, typename Mix>
bool follow(const EditState& e, Id leader, Id peer, const Leader& was, const Leader& now,
            Mix& m) {
    const Mix before = m;
    if (now.gain_db != was.gain_db && reaches(e, leader, peer, kGroupVolume)) {
        m.gain_db = group_follow_gain(peer_volume_mode(e, leader, peer), m.gain_db, was.gain_db,
                                      now.gain_db);
    }
    if (now.mute != was.mute && reaches(e, leader, peer, kGroupMute)) m.mute = now.mute;
    if (now.solo != was.solo && reaches(e, leader, peer, kGroupSolo)) m.solo = now.solo;
    return !(m == before);
}

// Session order for both kinds keeps two replicas' Compounds byte-identical
// (ADR-0287 rule 3).
template <typename Leader>
GroupFollow follow_all(const Snapshot& s, Id leader, const Leader& was, const Leader& now) {
    GroupFollow out;
    const EditState& e = *s.edit;
    for (const auto& t : e.tracks) {
        const TrackMix* cur = t->id == leader ? nullptr : s.mix.find(t->id);
        if (cur == nullptr) continue;
        TrackMix m = *cur;
        if (follow(e, leader, t->id, was, now, m)) out.tracks.push_back(m);
    }
    for (const Bus& b : e.buses) {
        const BusMix* cur = b.id == leader ? nullptr : s.mix.find_bus(b.id);
        if (cur == nullptr) continue;
        BusMix m = *cur;
        if (follow(e, leader, b.id, was, now, m)) out.buses.push_back(m);
    }
    return out;
}

}  // namespace

std::vector<Id> group_bus_peers(const EditState& e, Id member, std::uint8_t attr) {
    std::vector<Id> out;
    for (const Bus& b : e.buses) {
        if (b.id != member && reaches(e, member, b.id, attr)) out.push_back(b.id);
    }
    return out;
}

std::vector<TrackMix> group_follow(const Snapshot& s, const TrackMix& changed) {
    const TrackMix* was = s.mix.find(changed.track);
    if (was == nullptr) return {};
    return follow_all(s, changed.track, *was, changed).tracks;
}

std::vector<BusMix> group_follow_buses(const Snapshot& s, const TrackMix& changed) {
    const TrackMix* was = s.mix.find(changed.track);
    if (was == nullptr) return {};
    return follow_all(s, changed.track, *was, changed).buses;
}

GroupFollow group_follow_from_bus(const Snapshot& s, const BusMix& changed) {
    const BusMix* was = s.mix.find_bus(changed.bus);
    if (was == nullptr) return {};
    return follow_all(s, changed.bus, *was, changed);
}

std::vector<int> group_positions(const EditState& e, const Group& g) {
    std::vector<int> out;
    for (std::size_t i = 0; i < e.tracks.size(); ++i) {
        if (holds(g, e.tracks[i]->id)) out.push_back(static_cast<int>(i));
    }
    return out;
}

}  // namespace sonora::model
