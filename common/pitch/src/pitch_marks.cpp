// SPDX-License-Identifier: GPL-3.0-or-later
// Stub until slice D1 of ADR-0360 lands the dynamic-programming marks.
#include "sonora/pitch/marks.h"

namespace sonora::pitch {

bool find_pitch_marks(const std::vector<float>&, const Contour&, const MarkConfig&, PitchMarks&,
                      std::string& why) {
    why = "pitch marks are not built yet (ADR-0360 slice D1)";
    return false;
}

}  // namespace sonora::pitch
