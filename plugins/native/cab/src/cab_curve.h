// SPDX-License-Identifier: GPL-3.0-or-later
//
// The two parts of a cabinet's drawn curve that AS Cab's panel and AS Amp's
// share. Control threads: the first builds a response to draw it.
#pragma once

#include <cstdint>

#include "cab_model.h"

namespace sonora::native::cab {

// The response of one of the older six (s.cabinet 1 to 6), in dB at each hz.
// False if it cannot be built.
bool voiced_magnitude_db(const CabSetup& s, const float* hz, float* db, std::uint32_t n) noexcept;

// Adds the cuts that are in circuit, as cab_cuts.cpp takes them to be.
void add_cuts(double low_hz, double high_hz, double rate, const float* hz, float* db, std::uint32_t n) noexcept;

}  // namespace sonora::native::cab
