// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match models held as plugin files (ADR-0323 §2, ADR-0029 §6). Since
// Apply loads a fitted model through the plugin's file slots, the insert's
// state is the plugin's own (LV2 Turtle) and names its files in
// StateRef::files:
//
//   Plugin Files/<sha256 of the model>/<model sha>.nam
//   Plugin Files/<sha256 of the card>/<model sha>.card.json
//   Plugin Files/<sha256 of the eco variant>/<eco sha>.nam   (when it has one)
//
// The state's bytes no longer carry an "assets/tonematch/<sha>.nam" path, so
// what tonematch_assets.h reads from them finds nothing in such a session.
// This is the same knowledge read from the files list: which inserts hold a
// Tone Match model, whether its files are there, and what its card allows.
//
// A capture an amp insert holds is a "<sha>.nam" plugin file too; what makes
// a model Tone Match's is the card the same state names for it.
//
// Control-thread code: file I/O and allocation, never throws.
#pragma once

#include <string>
#include <vector>

#include "sonora/model/model.h"

namespace sonora::session_files {

struct ToneMatchPluginModel {
    std::string sha256;         // of the model: the card's and the model's file name
    model::PluginFileRef card;  // always set
    model::PluginFileRef nam;   // path empty when the state names a card and no model
};

// Every Tone Match model the document's insert states name as plugin files,
// in document order; one per state and model.
std::vector<ToneMatchPluginModel> tonematch_plugin_models(const model::Snapshot& document);

// One line per model whose file is missing from `folder` or is not the
// bytes the session named (the plugin passes audio through without it).
std::vector<std::string> tonematch_plugin_file_notices(const std::string& folder,
                                                       const model::Snapshot& document);

// A model among them whose card marks it non-commercial, or cannot be read
// (unclear means excluded, ADR-0011 §4.6).
bool session_has_nc_plugin_model(const std::string& folder, const model::Snapshot& document);

}  // namespace sonora::session_files
