// SPDX-License-Identifier: GPL-3.0-or-later
//
// Measures one reference file on common/spectral_match's grid: the same
// windows, gate and |L|^2 + |R|^2 as the engine's live curve (ADR-0419).
// Reads and decodes the whole file: a worker thread's job.
#pragma once

#include <atomic>
#include <string>

#include "sonora/spectral_match/band_curve.h"

namespace sonora::ui {

struct ReferenceAnalysis {
    bool ok = false;
    std::string error;   // why not, in words for the row
    double sample_rate = 0.0;
    double length_s = 0.0;
    spectral_match::Curve db{};
};

// `cancel` true ends it early, refused.
ReferenceAnalysis analyse_reference(const std::string& path, const std::atomic<bool>& cancel);

}  // namespace sonora::ui
