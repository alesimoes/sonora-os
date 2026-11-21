// SPDX-License-Identifier: GPL-3.0-or-later
//
// Policy checks on a parsed preset (ADR-0330 §3), in the manner of the
// ADR-0321/0323 card: every refusal is listed, none stops the others.
// The plugin catalog is injected so the contract tests run on a fake and
// the application binds it to the native plugin registry.
#pragma once

#include <string_view>

#include "sonora/presets/preset.h"
#include "sonora/presets/preset_codec.h"

namespace sonora::presets {

struct ParamRange {
    float min = 0.0f;
    float max = 0.0f;
};

// The native plugins a preset may name, and their declared parameter
// ranges. Only native ids: a third-party plugin is never in it.
class PluginCatalog {
public:
    virtual ~PluginCatalog() = default;
    virtual bool has_plugin(std::string_view plugin_id) const = 0;
    virtual bool param_range(std::string_view plugin_id, std::string_view param_id,
                             ParamRange& out) const = 0;
};

// Appends every refusal to `errors`; true when it appended none.
bool validate(const Preset& p, const PluginCatalog& catalog, Errors& errors);

// parse_preset() then validate(): what every reader of a file calls.
bool load_preset(std::string_view bytes, const PluginCatalog& catalog, Preset& out,
                 Errors& errors);

// Caps (ADR-0330 §3).
inline constexpr std::size_t kMaxName = 64;
inline constexpr std::size_t kMaxNotes = 2048;
inline constexpr std::size_t kMaxRecipe = 2048;
inline constexpr std::size_t kMaxAttribution = 512;
inline constexpr std::size_t kMaxChain = 32;
inline constexpr std::size_t kMaxTags = 16;
inline constexpr std::size_t kMaxCurvePoints = 512;
inline constexpr std::size_t kMaxMetrics = 64;

}  // namespace sonora::presets
