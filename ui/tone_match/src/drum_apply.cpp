// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_tone_match/drum_apply.h"

#include <algorithm>

namespace sonora::ui_tone_match {

namespace td = sonora::tonematch_drum;

namespace {

bool is_voice_param(td::Param p) {
    return p == td::Param::VoiceBlend || p == td::Param::VoiceSensitivity || p == td::Param::VoiceDelayMs ||
           p == td::Param::VoicePolarity;
}

}  // namespace

std::string drum_apply_label(td::DrumClass cls, bool native_chain) {
    return std::string("Tone Match Drum: ") + td::drum_class_name(cls) + (native_chain ? " (native chain)" : "");
}

std::string no_free_slot_text() { return "No free insert slot on this track. Free one, then Apply."; }

bool build_drum_apply_plan(const td::PluginState& st, PluginResolver& resolver, model::Id track,
                           const std::vector<std::uint8_t>& free_slots, const std::function<model::Id()>& reserve_id,
                           ApplyPlan& out, std::string& why) {
    if (free_slots.empty()) {
        why = no_free_slot_text();
        return false;
    }
    ResolvedPlugin rp;
    if (!resolver.resolve(kDrumPluginId, rp, why)) return false;
    ApplyPlan plan;
    plan.compound.label = drum_apply_label(st.cls, false);
    model::AddInsert op;
    op.track = track;
    op.insert = reserve_id();
    op.slot = free_slots.front();
    op.plugin = rp.ref;
    for (std::size_t i = 0; i < td::kParamCount; ++i) {
        const auto p = static_cast<td::Param>(i);
        if (is_voice_param(p)) continue;  // Voice is reserved: its blend stays at 0
        const std::string id = td::spec(p).id;
        if (std::find(rp.param_keys.begin(), rp.param_keys.end(), id) == rp.param_keys.end()) {
            why = "The Tone Match Drum plugin has no parameter '" + id + "'; nothing was applied.";
            return false;
        }
        op.params.push_back({id, st.at(p)});
    }
    plan.compound.ops.push_back(std::move(op));
    if (st.has_timbre)
        plan.notes.push_back(
            "The Timbre model is saved in the session's assets; the insert's values are written, but the model "
            "is linked through the plugin's own state, which Apply cannot write from here.");
    out = std::move(plan);
    return true;
}

bool build_native_chain_plan(const analyze::ChainProposal& chain, td::DrumClass cls, PluginResolver& resolver,
                             model::Id track, const std::vector<std::uint8_t>& free_slots,
                             const std::function<model::Id()>& reserve_id, ApplyPlan& out, std::string& why) {
    ApplyPlan plan;
    if (!build_apply_plan(chain, resolver, track, free_slots, reserve_id, plan, why)) return false;
    plan.compound.label = drum_apply_label(cls, true);
    out = std::move(plan);
    return true;
}

}  // namespace sonora::ui_tone_match
