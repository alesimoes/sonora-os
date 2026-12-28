// SPDX-License-Identifier: GPL-3.0-or-later
//
// The aligned average of several hits of one drum (plan §5.1 step 3): what
// every hit has in common stays, what differs under each (guitar, bass, hats)
// drops by up to 10 log10(n) dB. At each moment only the hits still free of
// their next onset take part, the extremes are left out, and the tail fades
// where too few remain. Offline only; allocates.
#pragma once

#include <vector>

#include "cut.h"

namespace sonora::analyze::drumkit_extract {

// `cuts[0]` is the reference the others are aligned to: pass the best first.
// Empty when `cuts` is.
Cut composite_of(const std::vector<Cut>& cuts);

}  // namespace sonora::analyze::drumkit_extract
