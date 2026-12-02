// SPDX-License-Identifier: GPL-3.0-or-later
//
// The two values the AS-2A's audio path and its side chain exchange, one
// sample at a time (ADR-0356). Kept in a header of its own so neither
// slice includes the other's classes. Both are plain data: nothing to size,
// nothing to free.
#pragma once

namespace sonora::dsp {

// Audio path -> side chain: the voltage at the junction of the 68k series
// resistor and the 10k / Limit switch (node A), volts.
struct As2aSideChainTap {
    float node_a_volts = 0.0f;
};

// Side chain -> audio path: the photocell's resistance, ohms; 1e9 is the
// largest value given (an open cell).
struct As2aCellState {
    float shunt_ohms = 1.0e9f;
};

}  // namespace sonora::dsp
