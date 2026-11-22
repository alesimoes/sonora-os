// SPDX-License-Identifier: GPL-3.0-or-later
//
// The eight drum feature families (ADR-0325 §1, plan ai.tone_match_drums §1
// metric table), measured on one hit and averaged over the clean hits. A
// drum is measured per hit and the figures are averaged, not the waveforms:
// a time-domain average would cancel a snare's noise wires and call the
// result "less wires". Offline only; allocates.
#pragma once

#include <cstddef>
#include <vector>

#include "sonora/analyze/instrument_profile.h"
#include "sonora/analyze/tone_features.h"

namespace sonora::analyze::drum {

// The analysis window starts this long before the onset (the rise is part
// of the hit).
constexpr double kPreMs = 2.0;

// Measures the hit whose onset is sample `onset` of `x` (48 kHz mono). The
// families of drum_families(cls); a value that cannot be measured (a hit cut
// by the end of the file, no body peak in the band) stays invalid.
FeatureSet measure_hit(const std::vector<float>& x, std::size_t onset, InstrumentClass cls);

// Mean of each value over the sets in which it is valid; valid when more than
// half the sets measured it.
FeatureSet average_hits(const std::vector<FeatureSet>& sets, InstrumentClass cls);

// measure_hit() of every onset, then average_hits(). `onsets` in samples.
FeatureSet measure_hits(const std::vector<float>& x, const std::vector<std::size_t>& onsets, InstrumentClass cls);

}  // namespace sonora::analyze::drum
