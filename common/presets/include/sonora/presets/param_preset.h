// SPDX-License-Identifier: GPL-3.0-or-later
//
// Presets of one native plug-in (ADR-0393): a name, the instrument it is for,
// and parameter values by the parameter's stable string id, in the units the
// processor's table declares. Nothing else: no state blob, no file, no
// bypass. One JSON form serves both tiers, `sonora.plugin-preset/1`:
//
//   { "format": "sonora.plugin-preset/1", "plugin": "eq",
//     "keep": ["..."],                       (optional)
//     "presets": [ { "name": "Vocal Clear", "group": "Vocals",
//                    "params": { "hpf_on": 1, "hpf_freq": 90 } } ] }
//
// A factory file (plugins/native/<plugin>/presets.json) lists many; a user's
// file holds one. A parameter a preset does not name goes to its default, so
// a preset sounds the same whatever was set before. An id the plug-in does
// not have is ignored by whoever applies the preset, so a file from another
// version still loads. `keep` names parameters that belong to the song and
// not to the sound (a tuner's key): no preset of the plug-in touches them.
//
// The chain presets of the AI family (preset.h, ADR-0330) are another thing:
// several plug-ins, targets and provenance.
#pragma once

#include <cstddef>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace sonora::presets {

inline constexpr const char* kParamPresetFormat = "sonora.plugin-preset/1";
inline constexpr const char* kParamPresetFormatPrefix = "sonora.plugin-preset/";
inline constexpr std::size_t kMaxParamPresetBytes = std::size_t{256} * 1024;
inline constexpr std::size_t kMaxParamPresetName = 64;  // bytes, of a name or a group
inline constexpr std::size_t kMaxParamPresets = 256;    // in one file
inline constexpr std::size_t kMaxPresetValues = 1024;   // in one preset

struct ParamPreset {
    std::string name;
    std::string group;  // "Vocals", "Kick"...: the menu's heading
    std::map<std::string, float> params;
};

struct ParamPresetFile {
    std::string plugin;  // the processor's directory under plugins/native
    std::set<std::string> keep;
    std::vector<ParamPreset> presets;
};

// What a processor's directory name looks like: [a-z0-9_], 1 to 64. The only
// text of a caller that ever reaches a path.
bool valid_native_name(std::string_view native);

// Empty when `name` can name a preset (or head a group), else why not:
// empty, too long, not UTF-8, a control character, a space at either end.
std::string preset_name_problem(std::string_view name);

// Parameters no preset ever holds or sets: whether the insert is on, what it
// costs the machine, where its key comes from, and a momentary listen or
// learn are the session's, not the sound's.
bool never_in_a_preset(std::string_view param_id);

// Strict: an unknown key, a wrong type, a repeated name or a newer version is
// refused with the reason, and `out` is left alone.
bool parse_param_presets(std::string_view bytes, ParamPresetFile& out, std::string& error);

// Canonical bytes; the same file always gives the same ones. False for what
// parse_param_presets() would refuse.
bool write_param_presets(const ParamPresetFile& file, std::string& out, std::string& error);

}  // namespace sonora::presets
