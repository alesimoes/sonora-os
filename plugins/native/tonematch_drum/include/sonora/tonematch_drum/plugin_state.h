// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match Drum's parameters, saved state and stage status (ADR-0325 §3,
// plan ai.tone_match_drums_neural §1.3 step 7). Signal order:
//   input -> Shape -> Timbre -> + Voice -> trim EQ -> output / mix
// Shape is our own fixed DSP (gate/expander, transient, compressor, 4-bell
// EQ, saturator): its fitted values are ordinary automatable parameters,
// so they live here. Timbre is a `.nam` session asset (ADR-0323). Voice is
// RESERVED (ADR-0327 §3): its parameters and asset reference exist so the
// state is final, but the stage stays inactive until slice D4 lands and the
// owner has not vetoed it (kVoiceAvailable).
//
// Ids are stable: automation and sessions name them. Append only; never
// reuse or rename.
//
//   {"version": 1, "class": "kick",
//    "timbre": {"sha256", "path", "architecture", "eco_sha256"?, "eco_path"?},
//    "voice":  {"sha256", "path", "wav_sha256", "wav_path"},
//    "params": {"input_db": 0.0, ...}}          // missing param = default
//
// "timbre" and "voice" may be absent (no fit yet / no Voice).
// Control-thread code: allocates, never on an audio thread, never throws.
#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "sonora/tonematch/model_asset.h"
#include "sonora/tonematch_drum/drum_class.h"
#include "sonora/tonematch_drum/voice_asset.h"

namespace sonora::tonematch_drum {

constexpr int kStateVersion = 1;

// Whether the Voice stage may run in this build. False until slice D4
// (player + trigger) merges after the owner's veto window (ADR-0327 §3).
constexpr bool kVoiceAvailable = false;

// "Aligned" adds this look-ahead so Voice lands on the hit's true onset; it
// is reported as latency (ADR-0011 Amendment 3: off by default, 0 samples).
constexpr double kAlignedLookaheadMs = 1.5;

enum class Param : std::size_t {
    InputDb,
    ShapeAmount,        // 0..1, 0 = Shape bypassed
    GateThresholdDb,    // -96 = off
    GateRangeDb,
    GateReleaseMs,
    TransientAttackDb,
    TransientSustainDb,
    CompThresholdDb,
    CompRatio,
    CompAttackMs,
    CompReleaseMs,
    Eq1FreqHz,
    Eq1GainDb,
    Eq2FreqHz,
    Eq2GainDb,
    Eq3FreqHz,
    Eq3GainDb,
    Eq4FreqHz,
    Eq4GainDb,
    SatDriveDb,
    TimbreVariant,      // 0 off, 1 auto (feather, eco when refused), 2 feather, 3 eco
    VoiceBlend,         // 0..1, default 0 until a fit sets it
    VoiceSensitivity,   // 0..1
    VoiceDelayMs,
    VoicePolarity,      // 0 normal, 1 inverted
    Aligned,            // 0 off (0 latency), 1 look-ahead kAlignedLookaheadMs
    TrimLowDb,
    TrimLowMidDb,
    TrimHighMidDb,
    TrimHighDb,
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
    bool stepped;
};

const std::array<ParamSpec, kParamCount>& param_specs() noexcept;
const ParamSpec& spec(Param p) noexcept;

struct PluginState {
    DrumClass cls = DrumClass::Kick;
    bool has_timbre = false;
    tonematch::ToneModelAsset timbre;
    bool has_voice = false;
    VoiceAsset voice;
    std::array<float, kParamCount> params{};

    float at(Param p) const noexcept { return params[static_cast<std::size_t>(p)]; }
};

PluginState default_state(DrumClass cls = DrumClass::Kick);

// Refusals (empty = accepted); out-of-range, non-finite, unknown keys, a
// newer version or an invalid asset are refused, never clamped. A refused
// state leaves `out` at the default.
std::vector<std::string> parse_state(std::string_view json_text, PluginState& out);
std::string format_state(const PluginState& s);
bool operator==(const PluginState& a, const PluginState& b);

// The latency the plugin reports: 0 unless Aligned is on.
long latency_samples(const PluginState& s, double sample_rate) noexcept;

// ---- stage status (the editor's Shape / Timbre / Voice strip) ----------

enum class Stage { Shape, Timbre, Voice };
const char* stage_name(Stage s) noexcept;

struct StageStatus {
    Stage stage = Stage::Shape;
    bool active = false;
    std::string reason;  // why inactive; empty when active
};

// The three stages in signal order, each with whether it runs and why not.
std::vector<StageStatus> stage_report(const PluginState& s, bool voice_available = kVoiceAvailable);

}  // namespace sonora::tonematch_drum
