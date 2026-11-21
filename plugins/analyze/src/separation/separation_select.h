// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which separation path runs (ADR-0328 §2). The rule that keeps the result
// honest: the path used is always named, a refused or failing model the
// operator asked for is an error, and the classical fallback happens only in
// `auto` mode, for a stated reason, never silently.
#pragma once

#include <functional>
#include <memory>
#include <string>

#include "model_loader.h"
#include "sonora/analyze/separation.h"

namespace sonora::analyze {

enum class SeparationMethod { automatic, model, hpss };

struct SeparationSelect {
    SeparationMethod method = SeparationMethod::automatic;
    std::string model_name;  // empty: the first model whose stems include "vocals"
    std::string models_dir;  // where manifest `file`s are
    std::string cards_root;  // where manifest `card`s are (the repository root)
    ModelPolicy policy;
    bool onnx_built = false;  // false: a model cannot run in this build
    // Reads a text file; injected so tests need no repository. Null = the filesystem.
    std::function<bool(const std::string& path, std::string& text)> read_text;
};

struct SeparationChoice {
    std::unique_ptr<SeparationBackend> backend;
    ManifestEntry entry;            // the model's entry when path is "model"
    bool has_entry = false;
    std::string fallback_reason;    // non-empty only when `auto` fell back to hpss
};

// The model an `auto` run would try: `model_name`, else the first entry whose
// stems include "vocals" (a full-mix separator; a drum-piece model is chosen
// by name). Null when none.
const ManifestEntry* pick_separation_entry(const Manifest& m, const SeparationSelect& opt);

// False with `error` when a model was asked for (or is present but corrupt)
// and cannot run. `digest` and `factory` are the loader's (ADR-0066 §3).
bool choose_separation(const Manifest& manifest, const SeparationSelect& opt, FileDigest& digest,
                       RunnerFactory& factory, SeparationChoice& out, std::string& error);

}  // namespace sonora::analyze
