// SPDX-License-Identifier: GPL-3.0-or-later
// Stub until slice D3 of ADR-0360 lands the TD-PSOLA render.
#include "psola_grain.h"
#include "sonora/pitch/contour_shifter.h"

namespace sonora::pitch {

bool PsolaContourShifter::render(const Planar&, uint32_t, const PitchMarks&, const RenderCurves&,
                                 Planar&, std::string& why) {
    why = "tune: the pitch-synchronous render is not built yet (ADR-0360 slice D3)";
    return false;
}

}  // namespace sonora::pitch
