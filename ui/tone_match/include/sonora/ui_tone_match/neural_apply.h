// SPDX-License-Identifier: GPL-3.0-or-later
//
// Apply for the neural fit (spec 5.7 and 6): the fitted model, by its sha256,
// and the ten Tone values as one insert on the track, one undo step named
// "Tone Match: guitar". The insert is an ordinary Tone Match plugin: its
// saved state (ADR-0323 section 3) names the model by its session path and
// carries the values, and every value is also an ordinary parameter, so
// nothing is hidden.
//
// Refusals leave the strip as it was: no free slot, the plugin not installed
// here, a parameter the plugin does not have, an invalid asset, a state file
// that could not be written.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "sonora/model/operations.h"
#include "sonora/tonematch/model_asset.h"
#include "sonora/ui_tone_match/tone_match_apply.h"
#include "sonora/ui_tone_match/tone_params.h"

namespace sonora::ui_tone_match {

// Where a plugin state's bytes go: the file the session names by their
// checksum ("Plugin State/<sha256>.state"). Content-addressed, so a state
// already there is not rewritten.
class StateWriter {
public:
    virtual ~StateWriter() = default;
    virtual bool write(const std::string& bytes, model::StateRef& ref, std::string& why) = 0;
};

// The production writer over a session folder (temporary name, then rename).
std::unique_ptr<StateWriter> make_folder_state_writer(const std::string& session_dir);

// The state document the plugin reads at load (plugin_state.h format_state).
std::string neural_state_bytes(const tonematch::ToneModelAsset& asset, const ToneValues& values);

bool build_neural_apply_plan(const tonematch::ToneModelAsset& asset, const ToneValues& values,
                             PluginResolver& resolver, StateWriter& writer, model::Id track,
                             const std::vector<std::uint8_t>& free_slots,
                             const std::function<model::Id()>& reserve_id, ApplyPlan& out, std::string& why);

}  // namespace sonora::ui_tone_match
