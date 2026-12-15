// SPDX-License-Identifier: GPL-3.0-or-later
//
// The layers (ADR-0379 §3): Gtr Body (band-pass 110-1000 Hz -> AS Saturator) and
// Gtr Presence (band-pass 1.6-5.2 kHz, notch at the largest 2.5-4.5 kHz
// resonance, default 3.3 kHz -3 dB Q 2 -> AS Saturator -> AS Imager, width from
// the target's side figures, at most 130 %, only when the guitar has a side).
// Their two send levels are found by damped Gauss-Newton (Levenberg 1944,
// Marquardt 1963; finite-difference Jacobian) against the real offline render.
// A layer adds power, so only a band the guitar lacks is theirs to fill; the
// spectral match (gr_match.h) shapes everything else, and keeps loudness.
// A layer too quiet to matter is left out. Offline only; allocates.
#pragma once

#include <atomic>
#include <string>
#include <vector>

#include "gr_audio.h"
#include "gr_metrics.h"
#include "sonora/api/guitar_rebuild.h"

namespace sonora::analyze::guitar_rebuild {

struct SolveOptions {
    int iterations = 3;  // Gauss-Newton steps
    const std::atomic<bool>* cancel = nullptr;
};

struct SendSolution {
    std::vector<api::RebuildLayer> layers;
};

// False with `error` for a render that failed; `cancelled` when the flag went up.
bool solve_layer_sends(const StereoBuffer& guitar, const SignalMeasure& current, const api::RebuildMeasure& target,
                       const SolveOptions& opt, SendSolution& out, bool& cancelled, std::string& error);

}  // namespace sonora::analyze::guitar_rebuild
