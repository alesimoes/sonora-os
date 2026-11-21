// SPDX-License-Identifier: GPL-3.0-or-later
//
// A manifest model run as a separator (ADR-0328 §3): the layout
// `waveform_stems_v1`, input [1, 2, N] and output [S, 2, N] or [1, S, 2, N].
// The graph sees one fixed-length chunk of waveform; this adapter does the
// rest (rate conversion, mono to stereo, overlapped chunks with a linear
// cross-fade, a finite-output check). Offline: it allocates and runs for
// seconds per minute of audio. Never from a `process`.
#pragma once

#include <memory>
#include <string>

#include "sonora/analyze/inference.h"
#include "sonora/analyze/separation.h"

namespace sonora::analyze {

// Null with `error` when the entry cannot be run by this adapter (not a
// separator, a layout or channel count it does not know, an unusable rate).
std::unique_ptr<SeparationBackend> make_model_backend(std::unique_ptr<ModelRunner> runner,
                                                      const ManifestEntry& entry, std::string& error);

}  // namespace sonora::analyze
