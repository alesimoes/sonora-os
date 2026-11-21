// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_master_assistant/bounce_loudness.h"

#include "sonora/ui_master_assistant/master_format.h"

namespace sonora::ui_master {

const char* owner_lost_notice() { return "The master chain no longer owns loudness: Normalise is on again."; }

BounceLoudnessView bounce_loudness_view(const analyze::LoudnessOwner& owner, bool override_on,
                                        double bounce_target_lufs, std::optional<double> chain_lufs) {
    BounceLoudnessView v;
    v.owned = owner.owned;
    if (!owner.owned) return v;
    v.chain_target_lufs = owner.target_lufs;
    v.ceiling_dbtp = owner.ceiling_dbtp;
    v.normalise_default = analyze::bounce_normalise_default(owner, true);
    v.line = analyze::loudness_owned_line(owner) + ".";
    v.override_on = override_on;
    if (!override_on) return v;

    if (chain_lufs) {
        v.has_gain = true;
        v.gain_db = bounce_target_lufs - *chain_lufs;
        v.sum_line = fmt("Chain %.1f LUFS  +  override %+.1f dB  =  bounce %.1f LUFS", *chain_lufs, v.gain_db,
                         bounce_target_lufs);
    } else {
        v.sum_line = "Run Master Assistant to see the gain the override adds.";
    }
    // Without a report the gain is unknown: the warning stays, because the
    // sign cannot be promised. A negative gain is a turn-down and is silent.
    v.warn = !v.has_gain ? true : analyze::override_warns(owner, v.gain_db);
    if (v.warn)
        v.warn_line = fmt("Peaks may exceed the chain's %.1f dBTP ceiling: the bounce caps sample peaks at -1 dBFS only.",
                          owner.ceiling_dbtp);
    return v;
}

}  // namespace sonora::ui_master
