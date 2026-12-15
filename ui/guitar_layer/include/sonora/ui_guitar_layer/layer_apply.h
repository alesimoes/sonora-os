// SPDX-License-Identifier: GPL-3.0-or-later
//
// Placing a rendered AS Guitar Layer (ADR-0381 §4): the members of one
// mix.plan.apply, built by model::layer_track_ops (the same builder the
// engine's tests use): the mono "<source> Layer" track with its source and
// region where the bounce began, its bus playing where the guitar plays, the
// track routed into it. One Compound, one undo step. The rendered file is
// checked against what its header says before anything is built: a file
// that is not the render (not mono float, another length) is refused.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "sonora/api/guitar_layer.h"
#include "sonora/model/operations.h"

namespace sonora::ui_guitar_layer {

// The session and the file as the caller read them.
struct PlaceTarget {
    model::Id output = model::kMasterOutput;   // where the guitar strip plays
    std::vector<std::string> bus_names;        // every bus in the session
    std::uint64_t frames = 0;                  // from the rendered file's header
    std::uint16_t channels = 0;
    std::uint64_t position = 0;                // its time reference
    bool floating = false;
};

bool build_layer_members(const api::LayerAnalysis& rendered, const PlaceTarget& t,
                         const std::function<model::Id()>& reserve_id, std::vector<model::Operation>& out,
                         std::string& why);

// The sidecar of the n-th render (n = 1: "<source> Layer", n >= 2:
// "<source> Layer n"), named with the analyser's own stem (api::layer_file_stem).
std::string sidecar_path(const std::string& session_folder, const std::string& source_name, int n = 1);

// Reads the newest render's sidecar: a re-render writes "Layer 2", "Layer 3"...
// and the edits the user made before it live only there. False: none.
bool read_newest_sidecar(const std::string& session_folder, const std::string& source_name,
                         const std::function<bool(const std::string&, std::string&)>& read, std::string& text);

}  // namespace sonora::ui_guitar_layer
