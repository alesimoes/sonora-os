// SPDX-License-Identifier: GPL-3.0-or-later
#include "head_facts.h"

namespace sonora::native::suites::amp_heads {

HeadFacts bulwark_facts() {
    HeadFacts f;
    f.channels = 3;
    // Every part: no drawing is published. The most is lead with the boost stage.
    f.assumed_parts = 60;
    return f;
}

}  // namespace sonora::native::suites::amp_heads
