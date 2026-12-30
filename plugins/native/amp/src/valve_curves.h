// SPDX-License-Identifier: GPL-3.0-or-later
//
// The voices' static valve curves (ADR-0392), solved from the published
// device laws in prepare and played back with first-order ADAA (adaa.h).
// Volts in, volts out, 0 at rest. Not real-time: a curve is some 10^5
// evaluations of a device law.
#pragma once

#include <vector>

#include "sonora/dsp/adaa.h"
#include "voice_spec.h"

namespace sonora::native::amp {

// The plate's swing for a voltage at the stage's grid resistor (inverting).
// The plate is on its load line; the grid's own current flows through
// r_source, so a positive swing is held near the cathode, as grid current
// does. What a static curve leaves out: the coupling capacitor charging on
// that current (blocking distortion), and, for an unbypassed cathode, grid
// current is found at the resting cathode voltage.
// `rest_cathode_v`, if given: the cathode's voltage at rest, above which the
// grid draws current.
bool build_triode_curve(const StageSpec& s, dsp::ValveCurve* out, double* rest_cathode_v = nullptr);

// One plate's swing for the drive at the grids of a push-pull pair, on the
// composite load line: v = (Ia - Ib) Raa / 4. Odd, so its harmonics are.
bool build_power_curve(const PowerSpec& p, dsp::ValveCurve* out);

// What the pair draws at a grid drive of +-x, over what it draws at rest, A:
// plates and screens of the two valves. Even in x, tabulated for x >= 0 at
// `step` volts, on the same load line as build_power_curve.
struct PowerCurrents {
    std::vector<double> plate, screen;
    double step = 1.0;
};
bool build_power_currents(const PowerSpec& p, PowerCurrents* out);

// A long-tailed pair: two triodes on their plate loads over a shared bias
// resistor and tail, the second grid held. supply_v 0: none.
struct InverterSpec {
    double supply_v = 0.0;
    double r_a = 82e3, r_b = 100e3;  // the driven plate's load, the other's
    double r_bias = 470.0, r_tail = 14.7e3;
    double r_source = 40e3;  // what the driven grid's current works against (estimated)
};

// Volts at the power grids in, volts at the power grids out: the pair's swing
// (half its plates' difference) against its own input, scaled to a
// small-signal gain of 1, so it moves no level and no tone until it limits.
bool build_inverter_curve(const InverterSpec& s, dsp::ValveCurve* out);

}  // namespace sonora::native::amp
