// SPDX-License-Identifier: GPL-3.0-or-later
//
// Short frames of a stereo buffer as powers per band: what the Master
// button's measures of time and of narrow peaks are made from. Offline.
#pragma once

#include <cstdint>
#include <vector>

#include "sonora/analyze/master_search.h"

namespace sonora::analyze::master2 {

struct Band {
    double lo_hz, hi_hz;
};

// Mean power per bin over the whole buffer, Hann frames of `size`, half
// overlapped, silent frames left out. Bin k is k * rate / size.
bool mean_spectrum(const StereoBuffer& a, std::uint32_t size, std::vector<double>& power);

// The mean square of `band` (both channels, zero-phase order does not matter
// here) in blocks of 20 ms, through two cascaded band-pass sections.
std::vector<double> band_blocks(const StereoBuffer& a, Band band);

// The mean square of the louder channel in blocks of 20 ms.
std::vector<double> level_blocks(const StereoBuffer& a);

double percentile_db(std::vector<double> power, double fraction);
double to_db(double power);

}  // namespace sonora::analyze::master2
