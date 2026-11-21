// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where a command finds the model manifest, the per-machine manifest and the
// model files (ADR-0328 §5), shared by `separate` and `models`. Command-line
// value first, then the environment, then the installed or build-tree layout.
// Nothing here reads the user's home or a session.
#pragma once

#include <string>

#include "model_loader.h"

namespace sonora::analyze {

struct ManifestArgs {
    std::string manifest;        // --manifest, else SONORA_MODELS_MANIFEST, else beside the binary
    std::string local_manifest;  // --local-manifest, else SONORA_MODELS_LOCAL_MANIFEST, else none
    std::string models_dir;      // --models-dir, else SONORA_MODELS_DIR, else the manifest's folder
    std::string cards_root;      // --cards-root, else SONORA_CARDS_ROOT, else guessed (see below)
};

// Fills the empty fields from the environment and the binary's layout.
// `exe_dir` is the directory of the running binary (may be empty).
void resolve_manifest_args(ManifestArgs& a, const std::string& exe_dir);

// Cards live in the repository (`brain/models/<name>.md`) and the manifest in
// `plugins/native/models/`: three folders up from the manifest, when it sits
// there; otherwise the current directory.
std::string guess_cards_root(const std::string& manifest_path);

// Loads the repository manifest and merges the local one when given. False
// with `error` on the first problem.
bool load_manifests(const ManifestArgs& a, Manifest& out, std::string& error);

}  // namespace sonora::analyze
