// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone Match plugin's parameters and saved state (ADR-0323 §3). Every
// control after the model is an ordinary automatable parameter (plan
// ai.tone_match_neural §1.2 step 8); the model itself is not a parameter but
// a reference to a session asset (model_asset.h).
//
// The ids are stable: automation and saved sessions name them. A new
// parameter is appended; an id is never reused or renamed.
//
// State JSON (written by the processor's get_state, read by set_state on the
// message thread, never on the audio thread):
//
//   {"version": 1,
//    "model": {"sha256": "...", "path": "assets/tonematch/<sha>.nam",
//              "architecture": "wavenet_feather",
//              "eco_sha256": "...", "eco_path": "..."},   // eco_* optional
//    "params": {"input_db": 0.0, ...}}                     // missing = default
//
// "model" may be absent (a fresh insert, no fit yet): the plugin passes
// audio through the post-model controls with the model stage bypassed.
#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "sonora/tonematch/model_asset.h"

namespace sonora::tonematch {

constexpr int kStateVersion = 1;

enum class Param : std::size_t {
    InputDb,
    GateThresholdDb,
    ModelVariant,  // 0 auto (feather, eco when refused), 1 feather, 2 eco
    CabIr,         // 0 off (default: the reference is miked), 1 on
    EqLowDb,
    EqLowMidDb,
    EqHighMidDb,
    EqHighDb,
    OutputDb,
    Mix,
    Count
};

constexpr std::size_t kParamCount = static_cast<std::size_t>(Param::Count);

struct ParamSpec {
    const char* id;
    float min;
    float max;
    float def;
    bool stepped;  // integer values only (choices and switches)
};

const std::array<ParamSpec, kParamCount>& param_specs() noexcept;
const ParamSpec& spec(Param p) noexcept;

struct PluginState {
    bool has_model = false;
    ToneModelAsset model;
    std::array<float, kParamCount> params{};  // set to defaults by default_state()
};

PluginState default_state();

// Refusals (empty = accepted). Out-of-range or non-finite values, unknown
// keys, a newer version and an invalid asset are refused, never clamped:
// a state that does not round-trip is a bug to see, not to hide.
std::vector<std::string> parse_state(std::string_view json_text, PluginState& out);
// Canonical JSON (sonora::json::write), keys in the order above.
std::string format_state(const PluginState& s);

bool operator==(const PluginState& a, const PluginState& b);

}  // namespace sonora::tonematch
