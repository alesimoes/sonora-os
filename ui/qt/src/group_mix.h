// SPDX-License-Identifier: GPL-3.0-or-later
//
// A fader, mute or solo move and the group members that follow it, tracks
// and aux buses, as one Compound (ADR-0041). Shared by the track strips
// (EditController) and the bus strips (SendController).
#pragma once

#include <vector>

#include "sonora/model/groups.h"
#include "sonora/model/operations.h"

namespace sonora::ui {

// The followers as SetMix and SetBusMix members after `leader`, each gain
// kept inside the fader's own range: a relative move must not push a peer
// past the end its fader can reach.
std::vector<model::Member> group_mix_members(const model::Snapshot& s, model::Member leader,
                                             std::vector<model::TrackMix> tracks,
                                             std::vector<model::BusMix> buses);

}  // namespace sonora::ui
