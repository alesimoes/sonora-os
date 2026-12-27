// SPDX-License-Identifier: GPL-3.0-or-later
//
// Renders audio along a TimeMap (ADR-0398 section 3): waveform-similarity
// overlap-add (WSOLA; Verhelst and Roelands, ICASSP 1993), offline.
// Pitch and formants stay; where the map is a plain shift the output is the
// input, sample for sample, once the splice into it has passed. Allocates.
#pragma once

#include <cstdint>
#include <string>

#include "sonora/pitch/shifter.h"
#include "sonora/pitch/time_map.h"

namespace sonora::pitch {

// `output` gets the map's heard length (the input's when the map is empty).
// Every channel is cut at the same places, chosen on their mix. False with
// `why` leaves `output` untouched.
bool warp_time(const Planar& input, uint32_t rate, const TimeMap& map, Planar& output,
               std::string& why);

}  // namespace sonora::pitch
