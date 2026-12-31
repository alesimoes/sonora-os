// SPDX-License-Identifier: GPL-3.0-or-later
//
// Who feeds the Master sum directly (ADR-0419, plan section 1): the sources
// whose shares the Reference view shows. A bus or an aux return, or a track
// routed straight to the Master; what sits under a bus counts inside it, and
// a hardware path goes past the Master. Buses first, then tracks, in the
// document's order. Pure.
#pragma once

#include <cstdint>
#include <vector>

#include "sonora/balance_tap.h"
#include "sonora/model/model.h"

namespace sonora {

struct BalanceFeeder {
    BalanceStrip strip;      // the engine's
    uint64_t strip_id = 0;   // the document's
    bool operator==(const BalanceFeeder& o) const {
        return strip.kind == o.strip.kind && strip.index == o.strip.index && strip_id == o.strip_id;
    }
    bool operator!=(const BalanceFeeder& o) const { return !(*this == o); }
};

struct BalanceFeeders {
    std::vector<BalanceFeeder> list;   // empty when there are too many
    bool too_many = false;             // more than the tap has slots for
};

// `engine_tracks` and `engine_buses`: the session's capacities; a strip past
// them does not play.
BalanceFeeders master_feeders(const model::Snapshot& doc, uint32_t engine_tracks,
                              uint32_t engine_buses);

}  // namespace sonora
