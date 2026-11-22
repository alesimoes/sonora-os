// SPDX-License-Identifier: GPL-3.0-or-later
//
// Seeded neutral test signals for the search when the session has no dry
// track of the role (plan ai.reference_fx_analysis §5.3). Offline; allocates.
#pragma once

#include "sonora/analyze/refx_pipeline.h"

namespace sonora::analyze::refx {

// Mono (L = R) white-noise bursts of 0.2 s, 2.4 s apart, `bursts` of them,
// with a 1.6 s gap after the last: free decays for the blind reverb estimate.
RefxStereo burst_train(double rate, long long seed, int bursts = 5);

// Mono stationary white noise: what the delayed-copy estimate reads best.
RefxStereo steady_noise(double rate, long long seed, double seconds = 6.0);

// Independent noise on L and R: a unit-width source (side = mid).
RefxStereo wide_noise(double rate, long long seed, double seconds = 6.0);

}  // namespace sonora::analyze::refx
