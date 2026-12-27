// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a preset means for the plug-in the panel shows (ADR-0393), without the
// window: which processor of ours a catalog entry is, which of its parameters
// a preset holds, the values a preset stands for on this build of it, and
// which preset the insert's values are. No Qt, no files, no document.
#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

#include "sonora/api/messages.h"
#include "sonora/presets/param_preset_library.h"

namespace sonora::ui {

using ParamValues = std::map<std::string, float>;

inline constexpr const char* kDefaultPresetId = "default";
inline constexpr const char* kUserPresetGroup = "Your presets";

// The directory under plugins/native of an LV2 entry of ours, stereo or mono;
// "" for anything else. A VST3 entry's values are normalised and its keys are
// numbers, so a preset in plain units by name does not fit it.
std::string preset_native(const api::PluginInfo& plugin);

// The value `p` can hold nearest to `v`: in its range, on a step if it has steps.
float held_value(const api::PluginParam& p, float v);

struct PresetRow {
    std::string id;     // kDefaultPresetId, or the library's
    std::string name;
    std::string group;  // "" for the default settings
    bool user = false;
    ParamValues values;  // every parameter a preset of this plug-in holds
};

// The rows of the menu: the plug-in's defaults, then the list's entries. An
// id the plug-in lacks is ignored; a parameter a preset does not name stands
// at its default.
std::vector<PresetRow> preset_rows(const api::PluginInfo& plugin, const presets::ParamPresetList& list);

// `now` without what a preset never holds: what Save writes.
ParamValues preset_values(const api::PluginInfo& plugin, const std::set<std::string>& keep, const ParamValues& now);

// The row the insert's values are, `last` first when several are the same
// (two presets may agree on a build that lacks a control); null for none.
const PresetRow* matching_row(const std::vector<PresetRow>& rows, const ParamValues& now, const std::string& last);
const PresetRow* find_row(const std::vector<PresetRow>& rows, const std::string& id);

}  // namespace sonora::ui
