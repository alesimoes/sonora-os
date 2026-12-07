// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/phase2/kit_stage.h"

#include <algorithm>

#include "synctracks/phase2/kit_gesture.h"
#include "synctracks/phase2/kit_plan.h"
#include "synctracks/sync_pipeline.h"

namespace sonora::analyze::synctracks {

namespace {

bool holds(const UnitSpec& u, std::uint64_t id) {
    return std::find(u.track_ids.begin(), u.track_ids.end(), id) != u.track_ids.end();
}

}  // namespace

std::size_t kit_unit_of(const std::vector<UnitSpec>& units, const std::vector<std::uint64_t>& kit_ids) {
    if (kit_ids.empty()) return units.size();
    for (std::size_t i = 0; i < units.size(); ++i)
        if (holds(units[i], kit_ids.front()))
            return std::all_of(kit_ids.begin(), kit_ids.end(), [&](std::uint64_t id) { return holds(units[i], id); })
                       ? i
                       : units.size();
    return units.size();
}

std::string kit_refusal(const UnitSpec& kit, const KitInput& in) {
    if (!in.confirmed) return "drums not aligned: confirm the kit list first";
    for (std::uint64_t id : in.members_wanted)
        if (!holds(kit, id))
            return "drums not aligned: track " + std::to_string(id) +
                   " is the same source as a kit track; add it to the kit and confirm the list";
    if (in.hits.empty()) return "drums not aligned: no kick or snare found in the kit";
    return std::string();
}

void run_kit_stage(const KitStageSettings& set, double rate, const UnitSpec& kit, std::size_t unit, const Members& mics,
                   const std::vector<Onset>& onsets, std::vector<Target>& targets, KitStageResult& out) {
    out = KitStageResult{};
    out.unit = unit;
    std::string error;
    if (!set.analyse) {
        out.refusal = "drums not aligned: no drum analysis";
        return;
    }
    // The analysis ties each hit to an onset, so the hits the pooled picker
    // merged into a neighbour must be there before it runs.
    const KitEvents events = kit_gesture_onsets(mics, rate, onsets);
    if (!set.analyse(kit, mics, events.onsets, out.input, error)) {
        out.refusal = error.empty() ? "drums not aligned: the drum analysis found no grid" : error;
        return;
    }
    out.input.onsets = events.onsets;  // the stage's, whatever the analysis left there
    out.input.hidden = events.hidden;
    out.input.gestures = kit_gestures(out.input, rate);
    out.refusal = kit_refusal(kit, out.input);
    if (!out.refusal.empty()) return;
    KitSettings ks;
    ks.rate = rate;
    ks.preset = set.preset;
    ks.tolerance_ms = set.tolerance_ms;
    ks.scan_ms = set.scan_ms;
    out.plan = plan_kit(mics, out.input, ks);
    targets = kit_gesture_targets(out.input, out.plan);
    out.ran = true;
}

}  // namespace sonora::analyze::synctracks
