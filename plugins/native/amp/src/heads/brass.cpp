// SPDX-License-Identifier: GPL-3.0-or-later
//
// Brass: two volumes and no master. Note section 2.
// Sourced: every stage, inverter, power stage, feedback.
// Assumed: the cascade's coupling (none is published), voltages, transformer.
#include "heads.h"

namespace sonora::native::amp {

HeadSpec brass(const HeadSwitches&) {
    // Its slice writes it. No cells: refused, and AS Amp says so.
    return {};
}

}  // namespace sonora::native::amp
