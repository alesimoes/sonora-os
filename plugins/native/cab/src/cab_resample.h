// SPDX-License-Identifier: GPL-3.0-or-later
//
// A response brought from its own rate to another one: AS Cab's loads and
// CabStage (cab_stage.h) convert the same way.
#pragma once

#include <cstddef>
#include <vector>

namespace sonora::native::cab {

// Offline rate conversion with the shared polyphase resampler (ADR-0180),
// run in load_ir(), never in process(). The stage's group delay D (high-rate
// samples) is raised to a multiple of p*q when the table allows, so it is a
// whole number of output samples (D/q) and the response lands exactly on the
// session's sample grid; the first D/q outputs are dropped. Otherwise (an
// exotic ratio) D stays a multiple of p and is rounded to a sample.
// Not real-time. False, y unspecified, for a ratio the resampler cannot reach.
bool resample(const float* x, std::size_t n, double from, double to, std::vector<double>& y);

}  // namespace sonora::native::cab
