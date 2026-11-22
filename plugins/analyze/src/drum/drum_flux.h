// SPDX-License-Identifier: GPL-3.0-or-later
//
// The onset detector of the drum pass (ADR-0325 §1): a log-magnitude spectral
// flux. A level-rise detector fails on a mix, where a sustained bass line sits
// under the kick at the same frequencies; the flux counts bins that rose
// against their own recent past, so a held note is flat and a hit is not.
// Offline only (sonora-analyze); allocates.
#pragma once

#include <cstddef>
#include <vector>

namespace sonora::analyze::drum {

// Rough onset positions (sample indices into a 48 kHz mono signal, within
// about 20 ms before the true onset), in time order. The caller refines them.
std::vector<std::size_t> flux_onsets(const std::vector<float>& x);

}  // namespace sonora::analyze::drum
