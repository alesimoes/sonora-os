// SPDX-License-Identifier: GPL-3.0-or-later
//
// Slice L1 of planning/plans/native-classic-heads.md writes this file. Until
// then no speaker has a load, and a head is refused with that reason. Nothing
// defines box_stiffening() yet and nothing calls it: a use does not link.
#include "cab_load.h"

namespace sonora::native::cab {

bool speaker_load(std::uint32_t, std::uint32_t, dsp::Value, dsp::SpeakerLoad*) noexcept { return false; }

}  // namespace sonora::native::cab
