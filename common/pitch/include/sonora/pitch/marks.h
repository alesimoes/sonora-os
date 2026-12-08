// SPDX-License-Identifier: GPL-3.0-or-later
//
// Pitch marks (ADR-0360 section 2.2): one mark per glottal cycle in voiced
// stretches, chosen by dynamic programming over candidate peaks of the signal
// low-passed near 1.5 x the local f0, with a cost for departing from the pYIN
// period and a reward for peak height; in unvoiced stretches a mark every
// fixed 5 ms. Written from the published TD-PSOLA pitch-marking literature,
// no code taken. Offline, allocates. Implemented by slice D1
// (src/pitch_marks.cpp).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "sonora/pitch/tracker.h"

namespace sonora::pitch {

// positions and voiced have the same size; positions are strictly increasing
// sample indices of the analysed input, all below length.
struct PitchMarks {
    uint32_t rate = 0;
    std::size_t length = 0;
    std::vector<std::size_t> positions;
    std::vector<uint8_t> voiced;

    std::size_t size() const { return positions.size(); }
};

struct MarkConfig {
    double lowpass_f0_factor = 1.5;  // low-pass corner as a multiple of the local f0
    double unvoiced_step_ms = 5.0;
    double period_weight = 1.0;  // cost of departing from the tracked period
    double height_weight = 1.0;  // reward for the candidate peak's height
};

// Checks the invariants above; false with `why` naming the first broken one.
inline bool validate_pitch_marks(const PitchMarks& marks, std::string& why) {
    if (marks.positions.size() != marks.voiced.size()) {
        why = "pitch marks: positions and voicing differ in count";
        return false;
    }
    for (std::size_t i = 0; i < marks.positions.size(); ++i) {
        if (marks.positions[i] >= marks.length) {
            why = "pitch marks: a mark lies past the end of the audio";
            return false;
        }
        if (i > 0 && marks.positions[i] <= marks.positions[i - 1]) {
            why = "pitch marks: marks are not in increasing order";
            return false;
        }
    }
    return true;
}

// `contour` is the pYIN track of the same `mono` input. False with `why` when
// the input is empty or the contour does not cover it; `out` is then untouched.
bool find_pitch_marks(const std::vector<float>& mono, const Contour& contour,
                      const MarkConfig& config, PitchMarks& out, std::string& why);

}  // namespace sonora::pitch
