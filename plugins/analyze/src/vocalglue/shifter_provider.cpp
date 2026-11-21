// SPDX-License-Identifier: GPL-3.0-or-later
#include "shifter_provider.h"

#if SONORA_VG_RUBBERBAND
#include "rubberband_shifter.h"
#endif

namespace sonora::analyze::vocalglue {

bool real_shifter_built() { return SONORA_VG_RUBBERBAND != 0; }

std::unique_ptr<pitch::PitchShifter> make_real_shifter() {
#if SONORA_VG_RUBBERBAND
    return std::make_unique<RubberBandPitchShifter>();
#else
    return nullptr;
#endif
}

}  // namespace sonora::analyze::vocalglue
