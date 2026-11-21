// SPDX-License-Identifier: GPL-3.0-or-later
//
// The one place the analyzer learns whether a real pitch shifter was built
// (ADR-0143 §4, ADR-0313 §4). The shifter is engine/pitch's Rubber Band one,
// compiled from the same source file, not copied: GPL-2.0-or-later, so it
// can sit in this GPL-3.0-or-later program (the copyright file of the
// packaged version says GPL-2+, checked 2026-11-20). cmake/vocalglue.cmake
// sets SONORA_VG_RUBBERBAND to 0 or 1; common/pitch has only the fake, which
// does not move pitch, so with 0 the harmony command refuses to run instead
// of writing unshifted copies.
#pragma once

#include <memory>

#include "sonora/pitch/shifter.h"

namespace sonora::analyze::vocalglue {

bool real_shifter_built();

// nullptr when real_shifter_built() is false.
std::unique_ptr<pitch::PitchShifter> make_real_shifter();

}  // namespace sonora::analyze::vocalglue
