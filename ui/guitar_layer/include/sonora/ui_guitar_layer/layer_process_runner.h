// SPDX-License-Identifier: GPL-3.0-or-later
//
// The production LayerRunner (ADR-0381 §4): the guitar strip is rendered
// offline by the engine (the BusRenderer seam Guitar Rebuild uses), then
//
//   sonora-analyze guitar-layer analyze <bounce> --source NAME --strip ID
//       --threshold T --out <doc>
//   sonora-analyze guitar-layer render <bounce> --analysis <doc>
//       --session <dir> [--reference <ref>] --out <doc>
//
// runs as a child process. The bounce is kept between an analysis and the
// renders that follow it for the same strip, so a render does not bounce
// again; it goes with the runner. Exit codes (ADR-0046): 0 written, 1
// failed, 2 usage, 130 cancelled.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "sonora/ui_guitar_layer/layer_runner.h"
#include "sonora/ui_guitar_rebuild/rebuild_process_runner.h"

namespace sonora::ui_guitar_layer {

using ui_guitar_rebuild::BusRenderer;

// The argv after the program.
std::vector<std::string> analyze_args(const AnalyzeRequest& r, const std::string& bounce, const std::string& out);
std::vector<std::string> render_args(const RenderRequest& r, const std::string& bounce, const std::string& doc_in,
                                     const std::string& session_dir, const std::string& out);

// `exe` empty: env SONORA_ANALYZE_EXE, else sonora-analyze next to the running
// binary; it must exist (else null, with `why`).
std::unique_ptr<LayerRunner> make_layer_process_runner(std::unique_ptr<BusRenderer> bounce,
                                                       std::function<std::string()> session_folder,
                                                       const std::string& exe, std::string& why);

}  // namespace sonora::ui_guitar_layer
