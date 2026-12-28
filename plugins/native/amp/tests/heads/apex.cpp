// SPDX-License-Identifier: GPL-3.0-or-later
#include "head_facts.h"

namespace sonora::native::suites::amp_heads {

HeadFacts apex_facts() {
    // Channel 3's plates and cathodes. V2A's cathode is not the 3.15 V printed,
    // which its own neighbours on the drawing rule out: 270 V through 100k to
    // the 230 V plate is 0.40 mA, so 2.04 V across the 5.1k (note section 7).
    static constexpr PrintedVoltage kVolts[] = {
        {0, 5, 142.0, 0.15}, {0, 6, 1.11, 0.15},
        {1, 6, 190.0, 0.15}, {1, 7, 1.45, 0.15},
        {2, 6, 230.0, 0.15}, {2, 7, 2.04, 0.15},
        {3, 6, 175.0, 0.15}, {3, 7, 1.30, 0.15},
        {4, 6, 185.0, 0.15}, {4, 7, 1.38, 0.15},
        {5, 7, 205.0, 0.15}, {5, 8, 1.77, 0.15},
        {5, 12, 105.0, 0.15},  // the follower
        {7, 9, 273.0, 0.15}, {7, 10, 263.0, 0.15},  // the inverter's plates
    };
    HeadFacts f;
    f.switches.channel = 2;
    f.voltages = kVolts;
    f.voltage_count = sizeof kVolts / sizeof kVolts[0];
    f.channels = 3;
    // The most is channel 2: the input's grid parts, two grid leaks, the volume.
    f.assumed_parts = 5;
    return f;
}

}  // namespace sonora::native::suites::amp_heads
