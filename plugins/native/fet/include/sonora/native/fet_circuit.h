// SPDX-License-Identifier: GPL-3.0-or-later
//
// The circuit AS-1176 runs: common/dsp's published one (dsp::FetCircuit, held
// to ngspice) with its release network changed, so that the RELEASE knob is
// the time the gain takes to come back.
//
// As published, half of the gate follows C22 through C9 at about a second,
// whatever the knob says. Measured on the plug-in (review of 2026-12-27) the
// reduction took 0.54 s to come back 63 % at the 59 ms setting, 1.3 s at 250 ms
// and 3.3 s at 1.16 s, and stayed down between the hits of a drum track. Two
// values change:
// - C9: 0.22 uF to 4.7 nF. The gate's second half then follows in 21 ms, under
//   the shortest release and slow enough (7.7 Hz) that the audio band sees the
//   gate it saw.
// - R57 and R56 over kReleaseScale. The reduction in dB is not proportional to
//   the control voltage, so it lags it: with the resistors as the knob's own
//   time constant it took 1.6 times the knob.
// The control's range in ms, the attack and the static curve's shape stay: at
// 20:1 from 11 dB the 63 % recovery is now 69, 244 and 1100 ms at 59, 250 and
// 1159 ms.
//
// Shared by process() and the suite.
#pragma once

#include "sonora/dsp/fet.h"

namespace sonora::native::fet {

constexpr double kReleaseScale = 1.6;
constexpr double kGateCapacitor = 4.7e-9;

inline dsp::FetCircuit circuit() noexcept {
    dsp::FetCircuit c;
    c.c9 = kGateCapacitor;
    c.r57 /= kReleaseScale;
    c.r56_max /= kReleaseScale;
    return c;
}

// R55 and R56 for the controls' values in ms.
inline double attack_ohms(const dsp::FetCircuit& c, double ms) noexcept { return ms * 1e-3 / c.c22 - c.r54; }
inline double release_ohms(const dsp::FetCircuit& c, double ms) noexcept {
    return ms * 1e-3 / (kReleaseScale * c.c22) - c.r57;
}

}  // namespace sonora::native::fet
