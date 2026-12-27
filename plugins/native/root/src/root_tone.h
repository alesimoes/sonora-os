// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Root's generated tone (ADR-0413 section 4): a sine that is pulled into
// phase with the input's own fundamental when there is one, so the two add
// instead of beating, and runs free when there is none.
#pragma once

#include "sonora/rt.h"

namespace sonora::native::root {

class RootTone {
public:
    void prepare(double sample_rate) noexcept;
    void reset() noexcept;
    // Every few samples: the pitch, and the input's amplitude as a sine.
    void control(double hz, double input_amplitude) noexcept SONORA_RT;
    // The next sample, amplitude 1; `x` is the input it listens to.
    double tick(double x) noexcept SONORA_RT;

private:
    double fs_ = 48000.0;
    double sin_ = 0.0, cos_ = 1.0, step_sin_ = 0.0, step_cos_ = 1.0;
    double in_phase_ = 0.0, quadrature_ = 0.0, detector_a_ = 0.0;
};

}  // namespace sonora::native::root
