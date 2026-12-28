// SPDX-License-Identifier: GPL-3.0-or-later
//
// Crown head: preamp gain and master. Note section 3. Its stack is the
// drawing's, which is not the older Crown voice's.
// Sourced: preamp, plate voltages, feedback. Doubtful: follower and power
// voltages, grid leaks. Assumed: transformer, the pentode version of the bias.
#include "heads.h"

namespace sonora::native::amp {

HeadSpec crown_head(const HeadSwitches&) {
    // Its slice writes it. No cells: refused, and AS Amp says so.
    return {};
}

}  // namespace sonora::native::amp
