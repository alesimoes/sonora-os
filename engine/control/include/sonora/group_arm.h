// SPDX-License-Identifier: GPL-3.0-or-later
//
// Who a record-arm press on one track arms with it (ADR-0041 §4, overlap by
// ADR-0287): the engine tracks of the members of every active arm-linked
// group that holds the track, one hop, each once. Control-thread code, the
// ArmPeers of install_session_commands(); the audio thread never calls it.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "sonora/model/model.h"

namespace sonora {

// Positional: engine track i plays the document's display track i. Empty
// when `engine_track` is past the document's tracks or links no arm group.
std::vector<std::size_t> arm_peer_tracks(const model::EditState& e, std::size_t engine_track);

// The sentence for the stereo tracks among `asked` (engine tracks) that a
// press which did arm others had to leave unarmed; empty when there is none.
// They are the ones worth a notice: the operator hears them in the monitors
// and would miss them only after the take.
std::string stereo_left_unarmed(const model::EditState& e, const std::vector<std::size_t>& asked);

}  // namespace sonora
