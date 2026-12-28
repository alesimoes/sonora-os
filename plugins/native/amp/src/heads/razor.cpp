// SPDX-License-Identifier: GPL-3.0-or-later
//
// Razor: two channels, high gain, beam tetrodes. Note section 1.
// Sourced: the lead channel, stack, inverter, power stage, feedback network.
// Assumed: supply voltages, transformer, the rhythm channel's untraced routing.
#include "heads.h"

namespace sonora::native::amp {

HeadSpec razor(const HeadSwitches&) {
    // Its slice writes it. No cells: refused, and AS Amp says so.
    return {};
}

}  // namespace sonora::native::amp
