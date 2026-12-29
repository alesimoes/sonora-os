// SPDX-License-Identifier: GPL-3.0-or-later
#include "head_facts.h"

namespace sonora::native::suites::amp_heads {

HeadFacts bulwark_facts() {
    HeadFacts f;
    f.channels = 3;
    // A cascade head (cascade.h): no parts list, its own tests.
    return f;
}

}  // namespace sonora::native::suites::amp_heads
