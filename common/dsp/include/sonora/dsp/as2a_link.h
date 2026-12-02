// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the AS-2A's audio path and its side chain say to each other, per
// sample (ADR-0356). One small header both halves include, so neither
// depends on the other's classes.
//
//   audio path --As2aSideChainTap--> side chain
//   side chain --As2aCellState-----> audio path
//
// Scale. The tap is in volts of the real circuit at the model's reference
// calibration: 0 dBFS at the input is +12 dBu at T1's primary, whatever
// internal trim the audio path applies to keep the tubes inside their range
// (As2aAudioPath::input_trim). So the side chain's thresholds do not move
// when the audio path's internal level does.
#pragma once

namespace sonora::dsp {

// The photocell's resistance when no light falls on it: the "cell absent"
// end of the shunt.
inline constexpr float kAs2aCellDarkOhms = 1.0e9f;

// The audio path to the side chain: the junction of the 68k series
// resistor and the 10k / Limit switch (research 5.1, the default tap).
struct As2aSideChainTap {
    float node_a_volts = 0.0f;
};

// The side chain to the audio path: the photocell's resistance, in parallel
// with the 100k at the first grid. kAs2aCellDarkOhms when dark.
struct As2aCellState {
    float shunt_ohms = kAs2aCellDarkOhms;
};

}  // namespace sonora::dsp
