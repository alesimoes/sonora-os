// SPDX-License-Identifier: GPL-3.0-or-later
//
// Forwarding header: the interface moved to chain_runner.h as ChainRunner
// (offline bounce S1, ADR-0305); the old name stays valid.
#pragma once

#include "sonora/chain_runner.h"

namespace sonora {

using InsertChainRunner = ChainRunner;

}  // namespace sonora
