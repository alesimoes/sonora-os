// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_presets/preset_strip.h"

namespace sonora::ui_presets {

void PresetStrip::clear_selection() {
    selected_id_.clear();
    has_selection_ = false;
}

void PresetStrip::refresh() {
    std::vector<presets::PresetEntry> entries;
    std::string error;
    status_.clear();
    items_.clear();
    if (!library_.list(family_, entries, error)) status_ = error;
    for (const auto& e : entries) {
        StripItem it;
        it.id = e.id;
        it.user = e.tier == presets::Tier::User;
        it.enabled = e.valid;
        it.reason = e.reason;
        it.label = e.valid ? e.name : e.file;
        items_.push_back(std::move(it));
    }
    if (has_selection_) {
        bool still = false;
        for (const auto& it : items_) still = still || (it.id == selected_id_ && it.enabled);
        if (!still) clear_selection();
    }
}

bool PresetStrip::select(const std::string& id) {
    status_.clear();
    for (const auto& it : items_) {
        if (it.id != id) continue;
        if (!it.enabled) {
            clear_selection();
            status_ = it.label + " cannot be used: " + it.reason;
            return false;
        }
        presets::Preset p;
        std::string error;
        if (!library_.get(id, p, error)) {
            clear_selection();
            status_ = error;
            return false;
        }
        selected_ = std::move(p);
        selected_id_ = id;
        has_selection_ = true;
        return true;
    }
    clear_selection();
    status_ = "That preset is no longer in the library.";
    return false;
}

bool PresetStrip::apply(PresetPluginResolver& resolver, const NeuralAssetProbe* neural,
                        model::Id track, const std::vector<std::uint8_t>& free_slots,
                        const std::function<model::Id()>& reserve_id, PresetPlan& out) {
    status_.clear();
    if (!has_selection_) {
        status_ = "Choose a preset first.";
        return false;
    }
    std::string why;
    if (!to_plan(selected_, resolver, neural, track, free_slots, reserve_id, out, why)) {
        status_ = why;
        return false;
    }
    return true;
}

bool PresetStrip::save_as(presets::Preset p, const std::string& name) {
    status_.clear();
    p.name = name;
    if (p.provenance.source == presets::Source::Factory) p.provenance.source = presets::Source::User;
    std::string id, error;
    if (!library_.put(p, id, error)) {
        status_ = error;
        return false;
    }
    refresh();
    return select(id);
}

bool PresetStrip::remove(const std::string& id) {
    status_.clear();
    std::string error;
    if (!library_.remove(id, error)) {
        status_ = error;
        return false;
    }
    refresh();
    return true;
}

}  // namespace sonora::ui_presets
