// SPDX-License-Identifier: GPL-3.0-or-later
//
// Ember: one channel, four gain stages, a pair of small pentodes. Note section 9.
// Sourced: its make-up. Assumed: every component value; the power end may start
// from the relative the note lists, still assumed.
#include "heads.h"

namespace sonora::native::amp {

HeadSpec ember(const HeadSwitches&) {
    // Its slice writes it. No cells: refused, and AS Amp says so.
    return {};
}

}  // namespace sonora::native::amp
