// SPDX-License-Identifier: GPL-3.0-or-later
//
// The edit as a target contour (ADR-0360 section 3). Per 5 ms frame:
//
//     target = note_target + drift_scale * (centre - median)
//            + vibrato_scale * vibrato + added_vibrato
//     note_target = median + correction * (degree - median)
//
// continuous in value and slope (raised-cosine joins); frames of unedited
// notes and every unvoiced frame have target = source exactly. One pure
// function: the editor draws exactly what the engine renders. Slice D2
// (src/target_contour.cpp).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "sonora/api/pitch_tune.h"
#include "sonora/pitch/analysis.h"
#include "sonora/pitch/contour_shifter.h"

namespace sonora::pitch {

// One value a frame of analysis.contour, all vectors the same length.
struct TargetContour {
    uint32_t rate = 0;
    std::size_t hop = 0;
    std::vector<float> source_cents;
    std::vector<float> target_cents;
    std::vector<float> formant_cents;
    std::vector<float> gain_db;
    std::vector<uint8_t> voiced;
};

// `edits` frames are samples of the analysed input. False with `why` when an
// edit falls outside the analysis or a shift would pass kRenderMaxCents;
// `out` is then untouched.
bool target_contour(const VoiceAnalysis& analysis, const api::TuneSpec& edits, TargetContour& out,
                    std::string& why);

// Pitch ratio 2^((target - source) / 1200), formant ratio and linear gain,
// frame for frame. Unvoiced frames get ratio 1.
RenderCurves curves_from_target(const TargetContour& target);

}  // namespace sonora::pitch
