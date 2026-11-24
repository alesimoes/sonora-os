// SPDX-License-Identifier: GPL-3.0-or-later
//
// The model behind the PresetStrip widget (plan ai.presets_agent section 6):
// the list of a family's presets in both tiers (invalid files greyed with
// their reason), one selection, Apply as one Compound, Save as and Delete in
// the user tier. Qt-free; the window in ui/qt binds it. Saving to the
// library is always a user action here (ADR-0330: never a tool).
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "sonora/presets/preset_library.h"
#include "sonora/ui_presets/preset_apply.h"

namespace sonora::ui_presets {

struct StripItem {
    std::string id;
    std::string label;   // the preset name, or the file name when invalid
    bool user = false;   // user tier (deletable), else factory
    bool enabled = true; // false: greyed, `reason` says why
    std::string reason;
};

class PresetStrip {
public:
    PresetStrip(presets::PresetLibrary& library, presets::Family family)
        : library_(library), family_(family) {}

    // Re-reads the folders. A folder that cannot be read leaves `status`.
    void refresh();
    const std::vector<StripItem>& items() const { return items_; }

    // Selects an enabled entry and loads it; false (selection cleared, status
    // set) for an unknown, greyed or unreadable one.
    bool select(const std::string& id);
    const std::string& selected_id() const { return selected_id_; }
    const presets::Preset* selected() const { return has_selection_ ? &selected_ : nullptr; }

    // The selected preset as one Compound (see to_plan); status = why not.
    bool apply(PresetPluginResolver& resolver, const NeuralAssetProbe* neural, model::Id track,
               const std::vector<std::uint8_t>& free_slots,
               const std::function<model::Id()>& reserve_id, PresetPlan& out);

    // Stores `p` in the user tier under a new name: a factory source becomes
    // `user`, so a factory file is never written. Selects the saved entry.
    bool save_as(presets::Preset p, const std::string& name);
    // Deletes a user entry; a factory one is refused.
    bool remove(const std::string& id);

    // The held, operator-visible message of the last refusal ("" when none).
    const std::string& status() const { return status_; }

private:
    void clear_selection();

    presets::PresetLibrary& library_;
    presets::Family family_;
    std::vector<StripItem> items_;
    std::string selected_id_;
    presets::Preset selected_;
    bool has_selection_ = false;
    std::string status_;
};

}  // namespace sonora::ui_presets
