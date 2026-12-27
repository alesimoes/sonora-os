// SPDX-License-Identifier: GPL-3.0-or-later
//
// The six sections of AS Air, from the knobs to coefficients, shared by
// process() and the response model, so what is drawn is what runs.
#pragma once

#include "air_shelf.h"
#include "sonora/dsp/biquad.h"
#include "sonora/native/air.h"
#include "sonora/rt.h"

namespace sonora::native::air {

// A section's Q: the classic law, the knob, or between them while the law
// switch fades (manual: 0 classic, 1 manual).
double section_q(int band, double manual, double knob_q) noexcept SONORA_RT;

// Section `band` (0..3 bells, 4 the 2.5 kHz shelf, 5 the air shelf, whose
// corner is air_hz) at this rate.
dsp::BiquadCoeffs section(int band, double gain_db, double q, double air_hz, double sample_rate,
                          const ShelfDesigner& shelves) noexcept SONORA_RT;

}  // namespace sonora::native::air
