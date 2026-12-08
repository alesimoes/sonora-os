// SPDX-License-Identifier: GPL-3.0-or-later
#include <utility>

#include "sonora/pitch/contour_shifter.h"

namespace sonora::pitch {

bool FakeContourShifter::render(const Planar& input, uint32_t rate, const PitchMarks& marks,
                                const RenderCurves& curves, Planar& output, std::string& why) {
    if (input.empty() || input[0].empty()) {
        why = "tune: no audio to render";
        return false;
    }
    const std::size_t frames = input[0].size();
    for (const std::vector<float>& ch : input) {
        if (ch.size() != frames) {
            why = "tune: the channels differ in length";
            return false;
        }
    }
    if (!refusal_.empty()) {
        why = refusal_;
        return false;
    }
    if (!validate_pitch_marks(marks, why) || !validate_render_curves(curves, frames, why)) {
        return false;
    }

    calls_.push_back(Call{input.size(), frames, rate, marks.size(), curves});
    Planar out = input;
    const std::size_t hop = curves.hop;
    for (std::size_t i = 0; i < frames; ++i) {
        const std::size_t f = i / hop;
        const float a = curves.gain[f];
        // Past the last frame centre the curve holds its last value.
        const float b = f + 1 < curves.gain.size() ? curves.gain[f + 1] : a;
        const float t = float(i % hop) / float(hop);
        const float g = a + (b - a) * t;
        // Multiplying by exactly 1 keeps unit curves bit-exact.
        if (g == 1.0f) continue;
        for (std::vector<float>& ch : out) ch[i] *= g;
    }
    output = std::move(out);
    return true;
}

}  // namespace sonora::pitch
