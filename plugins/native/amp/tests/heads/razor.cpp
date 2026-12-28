// SPDX-License-Identifier: GPL-3.0-or-later
#include "head_facts.h"

namespace sonora::native::suites::amp_heads {

HeadFacts razor_facts() {
    // The maker's stated travel (first research note): presence 10 dB at
    // 2 kHz, resonance 10 dB at the cabinet's resonance, ours at 120 Hz.
    static constexpr StatedRange kRanges[] = {
        {amp::HeadKnob::Presence, 2000.0, 10.0, 1.5},
        {amp::HeadKnob::Depth, 120.0, 10.0, 1.5},
    };
    HeadFacts f;
    // Where the ranges are read. They are the power amp's, and the suite's
    // test tone must reach it unclipped: on the lead channel 0.3 mV already
    // clips the preamp, and presence then reads 4.5 dB where it does 8.
    f.switches.channel = 0;
    f.switches.crunch = false;
    f.ranges = kRanges;
    f.range_count = 2;
    f.channels = 2;
    f.assumed_parts = 10;  // the rhythm channel's, which has the most; copied loads apart
    return f;
}

}  // namespace sonora::native::suites::amp_heads
