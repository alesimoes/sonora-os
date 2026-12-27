// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cmath>

#include "sonora/dsp/biquad.h"
#include "sonora/dsp/math.h"
#include "sonora/rt.h"

namespace sonora::native::root {

// Two pitches a string's own drift apart, not two notes: 35 cents.
inline bool same_note(double a, double b) noexcept {
    constexpr double kRatio = 1.0204;
    return a < b * kRatio && b < a * kRatio;
}

// The trapezoidal SVF's band-pass, 0 dB at `hz` and in phase there, which is
// what makes input + (G - 1) band a bell of gain G. A matched design has no use
// this low: at 500 Hz and 44.1 kHz the bilinear one narrows by under 0.1 %.
inline dsp::SvfCoeffs band_pass(double hz, double q, double fs) noexcept SONORA_RT {
    dsp::SvfCoeffs c;
    c.g = std::tan(dsp::kPi * hz / fs);
    c.k = 1.0 / q;
    c.m0 = 0.0;
    c.m1 = c.k;
    c.m2 = 0.0;
    return c;
}

}  // namespace sonora::native::root
