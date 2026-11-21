// SPDX-License-Identifier: GPL-3.0-or-later
//
// The three stage bands of the Tone Match Drum window (spec section 5):
// Shape, the plugin's own fixed DSP, as cards over its parameters
// (ADR-0325 section 3); Timbre, the fitted model; and Voice, reserved. The
// cards read the plugin state the fit produced, so what the window shows is
// exactly what Apply writes.
//
// Shape draws five cards in the plugin's signal order (Gate, Transient,
// Compressor, EQ, Saturator): the plugin state has one four-bell EQ, so the
// native chain's EQ pre and EQ post of the spec's section 5.1 are not two
// stages of this plugin (ADR-0325 wins over the spec's drawing).
#pragma once

#include <string>
#include <vector>

#include "sonora/tonematch_drum/plugin_state.h"
#include "sonora/ui_tone_match/drum_view.h"
#include "sonora/ui_tone_match/tone_match_view.h"

namespace sonora::ui_tone_match {

constexpr std::size_t kShapeCardCount = 5;

// Every parameter of Shape card `card` (0 Gate .. 4 Saturator), by id.
std::vector<std::string> shape_card_param_ids(std::size_t card);

// One card per Shape stage. A stage whose values all equal the plugin's
// defaults is a ghost ("No change"), so the chain's shape stays visible.
// `edited` lists the parameter ids changed after the match.
std::vector<DrumStageCardView> build_shape_cards(const tonematch_drum::PluginState& state,
                                                 const std::vector<std::string>& edited);

// A fitted model, or the ghost "Not fitted: Shape only." `nc`: the model's
// licence is non-commercial (ADR-0066).
DrumStageCardView build_timbre_card(const tonematch_drum::PluginState* state, bool nc);

// The reserved Voice card: disabled, no controls, never focusable
// (spec 5.3, 7.10). Its place never moves when the stage lands.
DrumStageCardView build_voice_card();

// The parameter cells of Shape card `card`, ranges from the plugin's own
// parameter table.
std::vector<CellSection> build_shape_cells(const tonematch_drum::PluginState& state, std::size_t card);

// "-6.0 dB", "3.2 kHz", "40 ms", "4.0:1" by the parameter's id.
std::string format_drum_param(const std::string& id, double value);

}  // namespace sonora::ui_tone_match
