// SPDX-License-Identifier: GPL-3.0-or-later
//
// to_plan (ADR-0330 §1, F1): a preset as ordinary insert operations in one
// Compound, one undo step, exactly the shape Tone Match's Apply writes
// (ui/tone_match/tone_match_apply.h), so a preset and a search result are the
// same thing to the session. Nothing is half applied: a plugin the catalog
// lacks, a parameter the plugin lacks, or too few free slots refuse the whole
// preset. A neural asset that is not installed never refuses and never gets a
// substitute: the plan is the native chain plus a warning.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "sonora/model/operations.h"
#include "sonora/presets/preset.h"

namespace sonora::ui_presets {

struct ResolvedPlugin {
    model::PluginRef ref;
    std::vector<std::string> param_keys;  // the parameters the plugin has
};

// The engine's plugin catalog, seen from the strip (same seam as the Tone
// Match window; one adapter can serve both).
class PresetPluginResolver {
public:
    virtual ~PresetPluginResolver() = default;
    virtual bool resolve(const std::string& plugin_id, ResolvedPlugin& out, std::string& why) = 0;
};

// Whether a neural asset (by sha256, ADR-0323) is installed in this session.
class NeuralAssetProbe {
public:
    virtual ~NeuralAssetProbe() = default;
    virtual bool installed(const std::string& sha256) const = 0;
};

struct PresetPlan {
    model::Compound compound;
    // What the operator must do by hand: an asset is the plugin's file
    // state, not a parameter.
    std::vector<std::string> notes;
    // What the preset wanted and this machine lacks (the neural asset).
    std::vector<std::string> warnings;
};

// `free_slots` are the strip's empty insert slots in order; the preset's
// chain, by its own slot order, takes them in turn. `neural` may be null
// (no asset is installed anywhere). `reserve_id` hands out the operations'
// ids, strictly increasing.
bool to_plan(const presets::Preset& preset, PresetPluginResolver& resolver,
             const NeuralAssetProbe* neural, model::Id track,
             const std::vector<std::uint8_t>& free_slots,
             const std::function<model::Id()>& reserve_id, PresetPlan& out, std::string& why);

// "Preset: Clean Glassy", the undo entry's label.
std::string preset_label(const presets::Preset& preset);

}  // namespace sonora::ui_presets
