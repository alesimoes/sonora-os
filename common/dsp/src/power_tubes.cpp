// SPDX-License-Identifier: GPL-3.0-or-later
//
// Slice A2 of planning/plans/native-classic-heads.md gives these their
// figures. Until then every type is pentode.h's default device, and says it
// is assumed.
#include "sonora/dsp/power_tubes.h"

namespace sonora::dsp {

PowerTube tube_6l6gc() noexcept { return {}; }
PowerTube tube_el34() noexcept { return {}; }
PowerTube tube_el84() noexcept { return {}; }
PowerTube tube_kt88() noexcept { return {}; }

}  // namespace sonora::dsp
