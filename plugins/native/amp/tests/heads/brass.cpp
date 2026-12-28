// SPDX-License-Identifier: GPL-3.0-or-later
//
// Nothing to hold Brass against but its parts: the 1970 drawing prints no
// voltage and no control range is stated (note section 2). Its own checks are
// in tests/test_head_brass.cpp.
#include "head_facts.h"

namespace sonora::native::suites::amp_heads {

HeadFacts brass_facts() {
    HeadFacts f;
    // The most of any switch position: cascade on, whose couplings are ours.
    f.assumed_parts = 23;
    return f;
}

}  // namespace sonora::native::suites::amp_heads
