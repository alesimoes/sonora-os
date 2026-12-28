// SPDX-License-Identifier: GPL-3.0-or-later
#include "head_facts.h"

namespace sonora::native::suites::amp_heads {

HeadFacts forge_facts() {
    // The drawing's voltages were not read.
    HeadFacts f;
    f.channels = 2;
    // The most is lead with boost: the input's grid parts, six supplies, master.
    f.assumed_parts = 9;
    return f;
}

}  // namespace sonora::native::suites::amp_heads
