// SPDX-License-Identifier: GPL-3.0-or-later
//
// Apex: three whole channels and one resonance. Note section 7, whose first
// paragraph says on what terms its values are used.
// Sourced: the preamp, inverter and feedback of the 50 W version. Assumed: the
// 100 W version's power section (tubes a side, supply, transformer).
#include "heads.h"

namespace sonora::native::amp {

HeadSpec apex(const HeadSwitches&) {
    // Its slice writes it. No cells: refused, and AS Amp says so.
    return {};
}

}  // namespace sonora::native::amp
