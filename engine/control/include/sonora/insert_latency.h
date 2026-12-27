// SPDX-License-Identifier: GPL-3.0-or-later
//
// One insert's own latency, from what its host said when it loaded and what
// its chain reports now. The host lists every plug-in's figure once, at load;
// after that it reports only the chain's total (contracts/plugin,
// LatencyChanged). While the total stands, the list does. Once it moves, a
// chain of one plug-in still says which moved; a longer one does not, and
// nullopt says so rather than keep a figure that no longer adds up.
#pragma once

#include <cstdint>
#include <optional>

#include "sonora/plugin/host_control.h"

namespace sonora {

// `chain_now`: the chain's latency in the plan, its host's block included.
std::optional<uint32_t> insert_latency(const plugin::control::Loaded& loaded, uint32_t chain_now,
                                       std::size_t instance);

}  // namespace sonora
