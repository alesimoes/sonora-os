// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which masking clashes Mix Balance may cut for (ADR-0315, amendment
// 2026-12-08, owner defaults). Cutting every pair that overlaps carved a
// real 34-track session into thin tracks; an engineer clears room for the
// lead vocal and between kick and bass, and leaves alone what a sub-bus
// already blends (two guitars on the guitar bus are meant to overlap).
//
//   - a track is cut only to make room for the lead (the leader), or
//   - kick against bass, either way;
//   - never between two tracks on the same sub-bus;
//   - the leader itself is never cut.
//
// The same rule decides the masking residuals, so a clash the analysis is
// not allowed to touch is never reported as left uncleared.
#pragma once

#include <map>
#include <string>

namespace sonora::analyze {

struct MaskTag {
    std::string role;  // vocal|bass|kick|snare|toms|cymbals|guitar|keys|other
    std::string bus;   // the sub-bus the track feeds; empty: straight to the Master
};

struct MaskRule {
    std::string leader;               // empty: no lead, so only kick against bass
    std::map<std::string, MaskTag> tags;  // by track id; a track without one is "other" on the Master

    // Whether `cut` may be cut to make room for `other`.
    bool may_cut(const std::string& cut, const std::string& other) const {
        if (cut == other || cut == leader) return false;
        const MaskTag a = tag(cut), b = tag(other);
        if (!a.bus.empty() && a.bus == b.bus) return false;
        if (!leader.empty() && other == leader) return true;
        return (a.role == "kick" && b.role == "bass") || (a.role == "bass" && b.role == "kick");
    }

private:
    MaskTag tag(const std::string& id) const {
        const auto it = tags.find(id);
        return it == tags.end() ? MaskTag{"other", ""} : it->second;
    }
};

}  // namespace sonora::analyze
