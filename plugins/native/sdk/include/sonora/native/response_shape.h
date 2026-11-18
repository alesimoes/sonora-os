// SPDX-License-Identifier: GPL-3.0-or-later
//
// Shared by the modulation processors' ResponseModels (ADR-0272, slice D):
// one period of an LFO, -1 .. +1, as `n` points from phase 0 to phase 1
// (the last point repeats the first, so the editor closes the loop), scaled
// by the depth the editor should show and offset by a phase in cycles (the
// right channel's stereo spread). Same function the processors run
// (dsp::Lfo::shape_at), so the graph is the waveform they use.
#pragma once

#include <cstdint>

#include "sonora/dsp/lfo.h"

namespace sonora::native {

inline void lfo_period(dsp::LfoShape shape, double depth, double phase_offset, float* y,
                       std::uint32_t n) noexcept {
    for (std::uint32_t i = 0; i < n; ++i) {
        const double phase = n > 1 ? double(i) / double(n - 1) : 0.0;
        y[i] = static_cast<float>(depth * dsp::Lfo::shape_at(shape, phase + phase_offset));
    }
}

}  // namespace sonora::native
