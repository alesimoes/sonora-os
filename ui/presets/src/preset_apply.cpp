// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_presets/preset_apply.h"

#include <algorithm>

namespace sonora::ui_presets {

std::string preset_label(const presets::Preset& preset) { return "Preset: " + preset.name; }

namespace {

bool has_key(const ResolvedPlugin& rp, const std::string& key) {
    return std::find(rp.param_keys.begin(), rp.param_keys.end(), key) != rp.param_keys.end();
}

bool build_insert(const presets::ChainSlot& slot, PresetPluginResolver& resolver, model::Id track,
                  std::uint8_t free_slot, const std::function<model::Id()>& reserve_id,
                  model::AddInsert& out, std::string& why) {
    ResolvedPlugin rp;
    if (!resolver.resolve(slot.plugin_id, rp, why)) return false;
    model::AddInsert op;
    op.track = track;
    op.insert = reserve_id();
    op.slot = free_slot;
    op.plugin = rp.ref;
    for (const auto& kv : slot.params) {  // std::map: sorted, so the plan is deterministic
        if (!has_key(rp, kv.first)) {
            why = "The " + slot.plugin_id + " plugin has no parameter '" + kv.first +
                  "'; nothing was applied.";
            return false;
        }
        op.params.push_back({kv.first, kv.second});
    }
    out = std::move(op);
    return true;
}

void neural_text(const presets::Preset& preset, const NeuralAssetProbe* neural, PresetPlan& plan) {
    if (!preset.neural) return;
    if (neural != nullptr && neural->installed(preset.neural->sha256)) {
        plan.notes.push_back("Choose the model in the Amp insert: Apply does not load it.");
        return;
    }
    plan.warnings.push_back(
        "This preset names a neural model that is not installed here; it was applied "
        "without it, with the native chain only.");
}

}  // namespace

bool to_plan(const presets::Preset& preset, PresetPluginResolver& resolver,
             const NeuralAssetProbe* neural, model::Id track,
             const std::vector<std::uint8_t>& free_slots,
             const std::function<model::Id()>& reserve_id, PresetPlan& out, std::string& why) {
    if (preset.chain.empty()) {
        why = "This preset has no native chain to apply.";
        return false;
    }
    if (preset.chain.size() > free_slots.size()) {
        why = "Needs " + std::to_string(preset.chain.size()) + " free insert slot" +
              (preset.chain.size() == 1 ? "" : "s") + "; this track has " +
              std::to_string(free_slots.size()) + ".";
        return false;
    }
    std::vector<const presets::ChainSlot*> order;
    for (const auto& s : preset.chain) order.push_back(&s);
    std::stable_sort(order.begin(), order.end(),
                     [](const auto* a, const auto* b) { return a->slot < b->slot; });
    PresetPlan plan;
    plan.compound.label = preset_label(preset);
    for (std::size_t i = 0; i < order.size(); ++i) {
        model::AddInsert op;
        if (!build_insert(*order[i], resolver, track, free_slots[i], reserve_id, op, why))
            return false;
        plan.compound.ops.push_back(std::move(op));
    }
    neural_text(preset, neural, plan);
    out = std::move(plan);
    return true;
}

}  // namespace sonora::ui_presets
