// SPDX-License-Identifier: GPL-3.0-or-later
//
// Apply for the neural fit (spec 5.7 and 6): the ten Tone values as one
// insert on the track, one undo step named "Tone Match: guitar". The insert
// is an ordinary Tone Match plugin and every value an ordinary parameter, so
// nothing is hidden. The model is not in the operation: a hosted plugin
// restores only its own format's state, so it follows as the plugin's
// "model" file slot once the insert runs (model_slot.h), and `model_path` is
// what that step loads.
//
// Refusals leave the strip as it was: no free slot, the plugin not installed
// here, a parameter the plugin does not have, an invalid asset.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "sonora/model/operations.h"
#include "sonora/tonematch/model_asset.h"
#include "sonora/ui_tone_match/tone_match_apply.h"
#include "sonora/ui_tone_match/tone_params.h"

namespace sonora::ui_tone_match {

struct NeuralApplyPlan {
    ApplyPlan plan;
    model::Id insert = 0;    // the AddInsert's id, for the file slot
    std::string model_path;  // session-relative: assets/tonematch/<sha256>.nam
};

bool build_neural_apply_plan(const tonematch::ToneModelAsset& asset, const ToneValues& values,
                             PluginResolver& resolver, model::Id track,
                             const std::vector<std::uint8_t>& free_slots,
                             const std::function<model::Id()>& reserve_id, NeuralApplyPlan& out, std::string& why);

}  // namespace sonora::ui_tone_match
