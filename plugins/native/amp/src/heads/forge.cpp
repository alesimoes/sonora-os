// SPDX-License-Identifier: GPL-3.0-or-later
//
// Forge: two channels with a boost each, a notch switch, and Focus in the
// feedback path. Note section 6 (the two-channel head, not the later
// three-channel one, which has no published drawing).
// Sourced: stages, stacks, power stage, feedback. Doubtful: boost and follower
// parts, which position of the notch is which. Assumed: routing, transformer.
#include "heads.h"

namespace sonora::native::amp {

HeadSpec forge(const HeadSwitches&) {
    // Its slice writes it. No cells: refused, and AS Amp says so.
    return {};
}

}  // namespace sonora::native::amp
