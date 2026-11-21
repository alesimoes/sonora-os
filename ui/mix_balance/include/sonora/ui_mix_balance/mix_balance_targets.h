// SPDX-License-Identifier: GPL-3.0-or-later
//
// The genre target table the band rows compare against, loaded here so the
// Qt layer never sees the analyzer's types (ADR-0007 section 1).
#pragma once

#include "sonora/ui_mix_balance/mix_balance_model.h"

namespace sonora::ui_mix_balance {

struct TargetSource {
    bool loaded = false;
    bool provisional = false;
    TargetLookup lookup;
};

// SONORA_MIX_TARGETS, else mix_targets.json beside the executable. A table
// that does not load strictly is not used: no band verdict is better than
// one against a table nobody checked.
TargetSource load_target_table();

}  // namespace sonora::ui_mix_balance
