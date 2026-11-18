// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/group_arm.h"

#include "sonora/model/groups.h"

namespace sonora {

std::vector<std::size_t> arm_peer_tracks(const model::EditState& e, std::size_t engine_track) {
    std::vector<std::size_t> peers;
    const auto& tracks = e.tracks;
    if (engine_track >= tracks.size()) return peers;
    // group_peers is already the deduplicated union in session order, so
    // each peer is armed once however many groups reach it.
    for (const model::Id id : model::group_peers(e, tracks[engine_track]->id, model::kGroupArm)) {
        for (std::size_t i = 0; i < tracks.size(); ++i) {
            if (tracks[i]->id == id) peers.push_back(i);
        }
    }
    return peers;
}

}  // namespace sonora
