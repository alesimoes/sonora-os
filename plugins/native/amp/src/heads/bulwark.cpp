// SPDX-License-Identifier: GPL-3.0-or-later
//
// Bulwark: three channels, rhythm and lead sharing one tone stack, big beam
// tetrodes. Note section 8.
// Sourced: only its make-up (stages a channel, tubes, power, what the controls
// do). Assumed: every component value.
#include "heads.h"

namespace sonora::native::amp {

HeadSpec bulwark(const HeadSwitches&) {
    // Its slice writes it. No cells: refused, and AS Amp says so.
    return {};
}

}  // namespace sonora::native::amp
