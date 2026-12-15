// SPDX-License-Identifier: GPL-3.0-or-later
//
// The match written into the session (ADR-0379 §6): under "Audio Files/", the
// bounce through the filter as a 32-bit float stereo WAV with the bounce's
// length and rate (what Apply checks before it adds the track), the per-bin
// gain as "<name>.spectral.f32" (common/spectral_match's gain file) and a
// "<name>.spectral.json" sidecar. Fills proposal.render with those relative
// paths. A name already in use gets a number; nothing is overwritten.
// Offline, writes files; never on an audio thread.
#pragma once

#include <string>

#include "gr_pipeline.h"

namespace sonora::analyze::guitar_rebuild {

// `session_dir`: the session's folder. `bus_name` and `reference_name`: file
// names as given (no folder). False with `error` when a file cannot be written.
bool write_render(const std::string& session_dir, const std::string& bus_name, const std::string& reference_name,
                  PipelineResult& result, std::string& error);

}  // namespace sonora::analyze::guitar_rebuild
