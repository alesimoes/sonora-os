// SPDX-License-Identifier: GPL-3.0-or-later
//
// The fitted model in the session (ADR-0323 §2): `.nam` files and the card
// under <session>/assets/tonematch/, named by the sha256 of their bytes. A
// file that is already there is never rewritten; every file lands by a
// rename, so a cancel or a crash leaves either a whole file or none. Nothing
// is written until the fit has a result worth keeping. Offline only;
// allocates.
#pragma once

#include <string>

#include "sonora/json/json.h"
#include "sonora/tonematch/card_tonematch.h"
#include "sonora/tonematch/model_asset.h"

namespace sonora::analyze::neural {

struct ModelFiles {
    std::string model_bytes;
    std::string eco_bytes;  // empty: no eco variant
    sonora::tonematch::Architecture architecture = sonora::tonematch::Architecture::WaveNetFeather;
};

// The asset record for `files` (shas, relative paths).
sonora::tonematch::ToneModelAsset asset_for(const ModelFiles& files);

// The card's text: the ADR-0069 identity fields, the trainer's ADR-0321
// `training` block verbatim, and the `tonematch` block. The model is named by
// its sound class and its sha, never by a reference, a product or a person.
std::string card_text(const sonora::tonematch::ToneModelAsset& asset, const sonora::json::Value& training,
                      const sonora::tonematch::TonematchBlock& block, std::string& error);

// Writes the model, the eco variant and the card. False with `error` when the
// session folder is missing, a write fails, or a file of that name holds other
// bytes than its name says.
bool store_assets(const std::string& session_dir, const sonora::tonematch::ToneModelAsset& asset,
                  const ModelFiles& files, const std::string& card, std::string& error);

}  // namespace sonora::analyze::neural
