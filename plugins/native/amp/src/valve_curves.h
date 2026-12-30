// SPDX-License-Identifier: GPL-3.0-or-later
//
// The voices' static valve curves (ADR-0392), solved from the published
// device laws in prepare and played back with first-order ADAA (adaa.h).
// Volts in, volts out, 0 at rest. Not real-time: a curve is some 10^5
// evaluations of a device law.
#pragma once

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

}  // namespace sonora::native::amp
