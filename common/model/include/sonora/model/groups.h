// SPDX-License-Identifier: GPL-3.0-or-later
//
// Mix and edit groups (ADR-0041, overlap by ADR-0287): what a move on one
// member does to the others. Control-thread code, shared by the interface
// (which sends the result as one Compound of SetMix) and by the engine
// (which reads who a group arms with the track). Nothing here runs on the
// audio thread: the audio callback only ever sees the per-track atomics the
// results end in.
//
// A track may be in several groups. A move on the leader reaches the members
// of every active group that holds the leader and links the attribute, one
// hop only: a peer's other groups do not chain (ADR-0287 rule 1).
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "sonora/model/model.h"

namespace sonora::model {

// How a peer's volume follows the leader's (ADR-0287 rule 2).
enum class VolumeMode : std::uint8_t { Relative, Absolute };

// The ids of the active groups that hold `track` and link `attr`, in the
// order of e.groups. Empty when none does.
std::vector<Id> linking_groups(const EditState& e, Id track, std::uint8_t attr);

// The union of those groups' members other than `track`, each once, in
// session track order. Empty when no active group links `attr` for it.
std::vector<Id> group_peers(const EditState& e, Id track, std::uint8_t attr);

// Absolute when any active volume-linking group holding both `leader` and
// `peer` is absolute, Relative otherwise: Absolute wins, so the result does
// not depend on the order the groups were made in.
VolumeMode peer_volume_mode(const EditState& e, Id leader, Id peer);

// The peers' mixes after `changed` replaced the mix `s` holds for
// changed.track. Volume follows peer_volume_mode (relative: the leader's dB
// change added once, clamped; absolute: the leader's new value); mute and
// solo are copied. Each peer appears at most once, in session track order,
// and only when it differs; a mix field no linking group carries is left as
// it is. Empty when nothing is linked.
std::vector<TrackMix> group_follow(const Snapshot& s, const TrackMix& changed);

// The aux buses the active groups link to `member` (a track or a bus) for
// `attr`, in bus order, without `member` itself.
std::vector<Id> group_bus_peers(const EditState& e, Id member, std::uint8_t attr);

// The buses' mixes that follow a track's change, as group_follow does.
std::vector<BusMix> group_follow_buses(const Snapshot& s, const TrackMix& changed);

struct GroupFollow {
    std::vector<TrackMix> tracks;
    std::vector<BusMix> buses;
};
// The same when the strip that moved is an aux bus.
GroupFollow group_follow_from_bus(const Snapshot& s, const BusMix& changed);

// A peer's gain when the leader's goes from `from_db` to `to_db`: what a
// fader ride sends the engine for each member (group_follow's volume rule).
float group_follow_gain(VolumeMode mode, float peer_db, float from_db, float to_db);

// Display positions of the group's members in `e`, ascending.
std::vector<int> group_positions(const EditState& e, const Group& g);

}  // namespace sonora::model
