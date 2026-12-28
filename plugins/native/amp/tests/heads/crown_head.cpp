// SPDX-License-Identifier: GPL-3.0-or-later
#include "head_facts.h"

namespace sonora::native::suites::amp_heads {

HeadFacts crown_head_facts() {
    // The drawing's plate and cathode of the first stage, the cold stage's cathode
    // and the follower's. The cold stage's printed 220 V plate is left out: no
    // supply gives it with the other three (crown_head.cpp).
    static constexpr PrintedVoltage kVolts[] = {
        {0, 4, 250.0, 0.15},
        {0, 5, 2.0, 0.15},
        {1, 7, 3.0, 0.15},
        {2, 8, 170.0, 0.15},
    };
    HeadFacts f;
    f.voltages = kVolts;
    f.voltage_count = sizeof kVolts / sizeof kVolts[0];
    // Two preamp supplies, the inverter's, and the capacitor between its plates.
    f.assumed_parts = 4;
    return f;
}

}  // namespace sonora::native::suites::amp_heads
