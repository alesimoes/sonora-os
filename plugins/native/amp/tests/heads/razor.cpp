// SPDX-License-Identifier: GPL-3.0-or-later
#include "head_facts.h"

namespace sonora::native::suites::amp_heads {

HeadFacts razor_facts() {
    // What the circuit as drawn gives at 2 kHz and at 120 Hz, our choice for
    // the cabinet's resonance. The maker states a nominal 10 dB with no
    // measurement conditions; the owner chose the drawing (2026-12-28).
    static constexpr StatedRange kRanges[] = {
        {amp::HeadKnob::Presence, 2000.0, 8.2, 1.5},
        {amp::HeadKnob::Depth, 120.0, 13.6, 1.5},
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
