// SPDX-License-Identifier: GPL-3.0-or-later
#include "head_facts.h"

namespace sonora::native::suites::amp_heads {

HeadFacts apex_facts() {
    // Channel 3's plates and cathodes. Weaker than a print beside a printed
    // supply: the rails here were worked back from these same voltages (apex.cpp),
    // so they check the valve's law and the resistors, not the rails.
    static constexpr PrintedVoltage kVolts[] = {
        {0, 5, 142.0, 0.15}, {0, 6, 1.11, 0.15},
        {1, 6, 190.0, 0.15}, {1, 7, 1.45, 0.15},
        {2, 6, 230.0, 0.15}, {2, 7, 3.15, 0.15},
        {3, 6, 175.0, 0.15}, {3, 7, 1.30, 0.15},
        {4, 6, 185.0, 0.15}, {4, 7, 1.38, 0.15},
        {5, 7, 205.0, 0.15}, {5, 8, 1.77, 0.15},
        {5, 12, 105.0, 0.15},  // the follower
    };
    HeadFacts f;
    f.switches.channel = 2;
    f.voltages = kVolts;
    f.voltage_count = sizeof kVolts / sizeof kVolts[0];
    f.channels = 3;
    // The most is channel 3: the input's grid parts, one coupling capacitor, a
    // supply for each of its seven valves, the volume, the inverter's supply.
    f.assumed_parts = 12;
    return f;
}

}  // namespace sonora::native::suites::amp_heads
