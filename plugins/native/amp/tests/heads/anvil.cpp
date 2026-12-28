// SPDX-License-Identifier: GPL-3.0-or-later
#include "head_facts.h"

namespace sonora::native::suites::amp_heads {

HeadFacts anvil_facts() {
    // Plate and cathode of each gain stage and the follower's cathode, the same on
    // both channels. The follower's printed plate is its supply after a drop that
    // is not modelled, so it is left out.
    static constexpr PrintedVoltage kVolts[] = {
        {0, 4, 200.0, 0.15},
        {0, 5, 1.6, 0.15},
        {1, 8, 280.0, 0.15},
        {1, 9, 2.0, 0.15},
        {2, 5, 384.0, 0.15},
        // Its two prints disagree: 0.22 mA through the 100k, 0.15 mA through the 39k.
        {2, 6, 6.0, 0.4},
        {3, 6, 213.0, 0.15},
        {3, 7, 1.6, 0.15},
        {3, 8, 216.0, 0.15},
    };
    HeadFacts f;
    f.voltages = kVolts;
    f.voltage_count = sizeof kVolts / sizeof kVolts[0];
    f.channels = 2;
    // The input stopper, the cold stage's coupling, and the inverter's input,
    // second grid and supply.
    f.assumed_parts = 5;
    return f;
}

}  // namespace sonora::native::suites::amp_heads
