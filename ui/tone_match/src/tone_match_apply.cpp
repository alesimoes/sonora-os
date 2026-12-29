// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_tone_match/tone_match_apply.h"

#include <algorithm>

namespace sonora::ui_tone_match {

std::string not_enough_slots_text(std::size_t needed, std::size_t free) {
    return "Needs " + std::to_string(needed) + " free insert slot" + (needed == 1 ? "" : "s") +
           "; this track has " + std::to_string(free) + ".";
}

bool build_apply_plan(const analyze::ChainProposal& chain, PluginResolver& resolver, model::Id track,
                      const std::vector<std::uint8_t>& free_slots, const std::function<model::Id()>& reserve_id,
                      ApplyPlan& out, std::string& why, const std::string& label) {
    if (chain.steps.empty()) {
        why = "There is no chain to apply.";
        return false;
    }
    if (chain.steps.size() > free_slots.size()) {
        why = not_enough_slots_text(chain.steps.size(), free_slots.size());
        return false;
    }
    ApplyPlan plan;
    plan.compound.label = label;
    for (std::size_t i = 0; i < chain.steps.size(); ++i) {
        const analyze::ProposalStep& s = chain.steps[i];
        if (s.target != analyze::StepTarget::Track) {
            why = "Tone Match writes to this track only; '" + s.plugin_id + "' is aimed elsewhere.";
            return false;
        }
        ResolvedPlugin rp;
        if (!resolver.resolve(s.plugin_id, rp, why)) return false;
        model::AddInsert op;
        op.track = track;
        op.insert = reserve_id();
        op.slot = free_slots[i];
        op.plugin = rp.ref;
        for (const auto& q : s.params) {
            if (std::find(rp.param_keys.begin(), rp.param_keys.end(), q.id) == rp.param_keys.end()) {
                why = "The " + s.plugin_id + " plugin has no parameter '" + q.id + "'; nothing was applied.";
                return false;
            }
            op.params.push_back({q.id, static_cast<float>(q.value)});
        }
        plan.compound.ops.push_back(std::move(op));
        if (!s.capture_id.empty())
            plan.notes.push_back("Choose the capture '" + s.capture_id + "' in the Amp insert: Apply does not load it.");
        if (!s.ir_id.empty())
            plan.notes.push_back("Choose the IR '" + s.ir_id + "' in the " + (s.plugin_id == "cab" ? "Cab" : "Amp") +
                                 " insert: Apply does not load it.");
    }
    out = std::move(plan);
    return true;
}

}  // namespace sonora::ui_tone_match
