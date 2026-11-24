// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Bounce window's loudness block under the ownership rule (spec 5.9,
// ADR-0318 section 1): one stage owns loudness. The predicate is
// analyze::master_loudness_owner(), read from the session; this file only
// turns its answer and the operator's Override into the words and flags the
// block shows. Without an assistant chain the block is today's (Normalise on,
// -12 LUFS), so nothing here changes it.
#pragma once

#include <optional>
#include <string>

#include "sonora/analyze/master_loudness_owner.h"

namespace sonora::ui_master {

struct BounceLoudnessView {
    bool owned = false;         // the master chain owns loudness
    bool override_on = false;   // the operator pressed Override (owned only)
    bool normalise_default = true;  // what Normalise opens as
    double chain_target_lufs = 0.0;
    double ceiling_dbtp = 0.0;
    std::string line;           // "Loudness set by the master chain (target -12 LUFS, -2 dBTP)."
    bool has_gain = false;
    double gain_db = 0.0;       // what the override adds to the chain's loudness
    std::string sum_line;       // override on: "Chain -12.0 LUFS  +  override +1.8 dB  =  bounce -10.2 LUFS"
    bool warn = false;          // peaks may exceed the chain's ceiling
    std::string warn_line;
};

// `bounce_target_lufs` is the stepper's figure; `chain_lufs` the integrated
// loudness of the last Master Assistant report, when there is one.
BounceLoudnessView bounce_loudness_view(const analyze::LoudnessOwner& owner, bool override_on,
                                        double bounce_target_lufs, std::optional<double> chain_lufs);

// Shown once when the owner changes from yes to no while the window is open.
const char* owner_lost_notice();

}  // namespace sonora::ui_master
