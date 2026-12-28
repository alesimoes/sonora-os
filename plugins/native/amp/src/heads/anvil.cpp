// SPDX-License-Identifier: GPL-3.0-or-later
//
// Anvil: two whole channels, a choice of rectifier and of power tubes.
// Note section 4 (the early two-channel circuit).
// Sourced: preamp with its voltages, power stage, bias, supply, feedback and
// the switch that opens it. Doubtful: one stack capacitor, one inverter plate.
// Assumed: transformer.
#include "heads.h"

namespace sonora::native::amp {

HeadSpec anvil(const HeadSwitches&) {
    // Its slice writes it. No cells: refused, and AS Amp says so.
    return {};
}

}  // namespace sonora::native::amp
