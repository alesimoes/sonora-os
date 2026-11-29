// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_tone_match/neural_apply.h"

#include <algorithm>

#include "sonora/tonematch/plugin_state.h"

namespace sonora::ui_tone_match {

bool build_neural_apply_plan(const tonematch::ToneModelAsset& asset, const ToneValues& values,
                             PluginResolver& resolver, model::Id track,
                             const std::vector<std::uint8_t>& free_slots,
                             const std::function<model::Id()>& reserve_id, NeuralApplyPlan& out, std::string& why) {
    if (free_slots.empty()) {
        why = not_enough_slots_text(1, 0);
        return false;
    }
    if (const auto refusals = tonematch::validate_asset(asset); !refusals.empty()) {
        why = "The model is not usable: " + refusals.front();
        return false;
    }
    ResolvedPlugin rp;
    if (!resolver.resolve("tonematch", rp, why)) {
        // Only Apply is refused: the fit is not lost, and the operator is told where it is.
        why += " The fitted model is kept in the session folder (assets/tonematch).";
        return false;
    }

    model::AddInsert op;
    op.track = track;
    op.slot = free_slots.front();
    op.plugin = rp.ref;
    for (std::size_t i = 0; i < tonematch::kParamCount; ++i) {
        const std::string id = tonematch::param_specs()[i].id;
        if (std::find(rp.param_keys.begin(), rp.param_keys.end(), id) == rp.param_keys.end()) {
            why = "The Tone Match plugin has no parameter '" + id + "'; nothing was applied.";
            return false;
        }
        op.params.push_back({id, values[i]});
    }
    // Last, after every refusal above: an id is only spent by an Apply that
    // goes ahead.
    op.insert = reserve_id();

    NeuralApplyPlan plan;
    plan.insert = op.insert;
    plan.model_path = asset.relative_path;
    plan.plan.compound.label = kApplyLabel;
    plan.plan.compound.ops.push_back(std::move(op));
    out = std::move(plan);
    return true;
}

}  // namespace sonora::ui_tone_match
