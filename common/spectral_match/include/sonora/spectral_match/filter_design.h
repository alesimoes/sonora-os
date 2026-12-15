// SPDX-License-Identifier: GPL-3.0-or-later
//
// From a gain curve to one filter (ADR-0379 §5). Minimum phase by default: the
// cepstral method (Oppenheim and Schafer, "Discrete-Time Signal Processing",
// §13.5): fold the real cepstrum of the log magnitude onto positive time and
// exponentiate. No pre-ringing, the delay is the filter's own group delay
// (small at the bass). Linear phase on request: the zero-phase impulse
// response rotated by half its length, pre-ringing and a latency of kFftSize / 2
// samples that the offline application removes.
// Offline only; allocates.
#pragma once

#include <string>
#include <vector>

#include "sonora/spectral_match/gain_curve.h"

namespace sonora::spectral_match {

enum class Phase { Minimum, Linear };

const char* phase_name(Phase p);   // "minimum", "linear"
bool parse_phase(const std::string& s, Phase& out);

// kFftSize taps. False with `error` for an invalid curve.
bool design_filter(const GainCurve& g, Phase phase, std::vector<float>& ir, std::string& error);

// ir as a magnitude response in dB at each of the curve's bins (for a check).
std::vector<double> response_db(const std::vector<float>& ir);

// Convolves x with ir by FFT and returns the first x.size() samples, after
// removing the filter's latency: kFftSize / 2 for Linear, none for Minimum.
bool apply_filter(const std::vector<float>& x, const std::vector<float>& ir, Phase phase, std::vector<float>& out,
                  std::string& error);

}  // namespace sonora::spectral_match
