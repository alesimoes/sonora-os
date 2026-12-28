// SPDX-License-Identifier: GPL-3.0-or-later
#include "head_facts.h"

namespace sonora::native::suites::amp_heads {

HeadFacts ember_facts() {
    HeadFacts f;
    // Every part: no drawing of this amplifier was found.
    f.assumed_parts = 44;
    return f;
}

}  // namespace sonora::native::suites::amp_heads
