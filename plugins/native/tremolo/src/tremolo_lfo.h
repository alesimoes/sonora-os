// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tremolo's LFO shapes, shared by process() and by the analytic response
// the editor draws (ADR-0272), so the graph is the waveform it runs.
#pragma once

#include <cmath>

#include "sonora/dsp/lfo.h"

namespace sonora::native::tremolo_lfo {

// tanh(4 x) / tanh(4): a square with a rise of about a tenth of a cycle.
constexpr double kSoftNorm = 1.0 / 0.99932929973906704;  // tanh(4)

inline double lfo_at(int shape, double phase) noexcept {
    if (shape == 2) return std::tanh(4.0 * dsp::Lfo::shape_at(dsp::LfoShape::Sine, phase)) * kSoftNorm;
    return dsp::Lfo::shape_at(shape == 1 ? dsp::LfoShape::Triangle : dsp::LfoShape::Sine, phase);
}

}  // namespace sonora::native::tremolo_lfo
