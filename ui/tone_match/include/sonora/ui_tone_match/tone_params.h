// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone tab's ten post-model controls (spec section 6 and 7, rows 27 to
// 36) as the Insert panel's cells (ADR-0304). Ids, ranges and defaults are
// the contract's (sonora/tonematch/plugin_state.h, ADR-0323 section 3); only
// the names, groups and readouts are the window's. The three differences the
// spec lists against the plugin's own strings are settled here, as display
// formatting: the model choice reads Auto / Full / Eco, Mix reads as a
// percentage and the gate at its floor reads Off.
#pragma once

#include <array>
#include <string>
#include <vector>

#include "sonora/tonematch/plugin_state.h"
#include "sonora/ui_tone_match/tone_match_view.h"

namespace sonora::ui_tone_match {

using ToneValues = std::array<float, sonora::tonematch::kParamCount>;

ToneValues tone_defaults();

// Four sections: "Input and gate", "Model", "Trim EQ", "Level".
std::vector<CellSection> tone_sections(const ToneValues& values);

// The readout: "-6.0 dB", "Off", "100 %", "Full", "On".
std::string tone_text(const CellParam& p, double value);

// Clamps to the contract's range and snaps a stepped value; false for an id
// the plugin does not have.
bool tone_clamp(const std::string& id, double& value);

// Index into ToneValues, or -1.
int tone_index(const std::string& id);

}  // namespace sonora::ui_tone_match
