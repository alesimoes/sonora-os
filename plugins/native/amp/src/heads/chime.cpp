// SPDX-License-Identifier: GPL-3.0-or-later
//
// Chime: small pentodes on a cathode resistor, no feedback, treble and bass
// only, and Cut across the inverter's plates. Note section 5. The 10k of its
// stack is not a middle control: write the network as drawn.
// Sourced: every stage, supply, 4k load. Assumed: Master (the original has
// none: at 10 it is out of circuit), transformer inductances.
#include "heads.h"

namespace sonora::native::amp {

HeadSpec chime(const HeadSwitches&) {
    // Its slice writes it. No cells: refused, and AS Amp says so.
    return {};
}

}  // namespace sonora::native::amp
