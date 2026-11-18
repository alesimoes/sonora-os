// SPDX-License-Identifier: GPL-3.0-or-later
//
// The saturator's three waveshaping curves, shared by process() and by the
// analytic response the editor draws (ADR-0272), so the graph cannot drift
// from the sound.
#pragma once

#include <cmath>

#include "sonora/native/saturator.h"

namespace sonora::native::saturator_curves {

using namespace saturator;

// The warm curve's constants, computed once at load (not per sample, and
// not as function-local statics, whose guard is a check on every call).
const double kWarmOffset = std::tanh(kWarmBias);
const double kWarmInvSlope = 1.0 / (1.0 - kWarmOffset * kWarmOffset);

// The curves, each with unit slope at the origin (the drive is divided out
// after them, so a small signal passes at unity gain). Templates, so the
// shape switch sits outside the per-sample loop.
struct Soft {
    static double f(double u) noexcept { return std::tanh(u); }
};
struct Warm {
    // tanh around a bias: the offset's own tanh is taken off, and the slope
    // there (1 - tanh^2 bias) divided out. Its mean is not zero for a loud
    // input; the DC blocker takes it.
    static double f(double u) noexcept { return (std::tanh(u + kWarmBias) - kWarmOffset) * kWarmInvSlope; }
};
struct Hard {
    // The cubic soft clipper u - u^3/3, which meets its flat top (2/3) with
    // matching value and zero slope at |u| = 1.
    static double f(double u) noexcept {
        const double c = u > 1.0 ? 1.0 : (u < -1.0 ? -1.0 : u);
        return c - c * c * c * (1.0 / 3.0);
    }
};

}  // namespace sonora::native::saturator_curves
