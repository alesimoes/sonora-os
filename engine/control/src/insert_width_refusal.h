// SPDX-License-Identifier: GPL-3.0-or-later
//
// An AddInsert or ReplaceInsert judged by the insert width rule (ADR-0367,
// contracts/api chain_width.h) against the strip's chain as it stands: a
// plug-in that cannot run at the width its slot is at, or a second insert
// that would widen a mono track. Control thread.
#pragma once

#include <cstdint>
#include <string>

#include "sonora/api/chain_width.h"
#include "sonora/model/model.h"
#include "sonora/plugin_scanner.h"

namespace sonora {

// "" when the chain takes `shape` at `slot`; else the refusal, naming
// `name`. `replaced`: the insert a ReplaceInsert takes out, 0 for none.
// The other inserts' shapes come from the catalog, then this run's probes;
// one neither knows is let through, as the host judges it at its start.
std::string insert_width_refusal(const PluginScanner::Catalog& catalog, const model::TrackEdit& strip,
                                 std::uint8_t slot, model::Id replaced, const api::InsertShape& shape,
                                 const std::string& name);

}  // namespace sonora
