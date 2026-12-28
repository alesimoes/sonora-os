// SPDX-License-Identifier: GPL-3.0-or-later
#include "head_facts.h"

namespace sonora::native::suites::amp_heads {

HeadFacts chime_facts() {
    HeadFacts f;
    // No stage voltage is printed but the inverter's plates, 140 V, which its own
    // supply and tail cannot give (chime.cpp): not held.
    // The input pair's grids and the other channel's plate (4), a bright switch's
    // open end, the Master, and the inverter's two grid capacitors.
    f.assumed_parts = 8;
    return f;
}

}  // namespace sonora::native::suites::amp_heads
