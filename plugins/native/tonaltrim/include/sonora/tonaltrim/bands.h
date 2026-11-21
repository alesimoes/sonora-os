// SPDX-License-Identifier: GPL-3.0-or-later
//
// The 24 analysis bands: ERB-spaced centres from 30 Hz to 16 kHz (ERB-number
// scale of B. R. Glasberg and B. C. J. Moore, "Derivation of auditory filter
// shapes from notched-noise data", Hearing Research 47, 1990), triangular
// weights over the STFT bins that sum to one between neighbouring centres,
// the pink reference each band is normalised by, and the per-band time
// constants. Built in prepare(); read only on the audio thread.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "sonora/rt.h"

#include "sonora/tonaltrim/config.h"

namespace sonora::tonaltrim {

double erb_number(double hz) noexcept;
double erb_number_to_hz(double erbn) noexcept;
// The 24 centres (Hz), identical at every rate and size.
std::array<double, kBands> band_centres() noexcept;
// Base attack time (s) of a band's gain (plan §5): 5 ms at >= 1 kHz, 20 ms
// at 100 Hz, 40 ms at <= 60 Hz, log-frequency interpolation between, never
// under two periods of the centre. Release is four times this.
double attack_seconds(double centre_hz) noexcept SONORA_RT;

struct BandTable {
    std::array<double, kBands> centre_hz{};
    std::array<std::uint32_t, kBands> first_bin{};
    std::array<std::uint32_t, kBands> bin_count{};
    std::vector<double> weights;  // flat: band b's weights from offset[b]
    std::array<std::uint32_t, kBands> offset{};
    // sum_k w_k * ref_k with ref_k the expected periodogram of a 1/f (pink)
    // density through the exact Hann kernel: a band's level is its power
    // over this, so pink noise reads flat, the lowest bins included.
    std::array<double, kBands> pink_ref{};
    // Equivalent number of independent bins ((sum w)^2 / sum w^2 over the
    // Hann ENBW of 1.5 bins): the dof the peak detector's scatter uses.
    std::array<double, kBands> bins_eff{};

    // Allocates. n is the STFT size, a power of two.
    bool build(double rate, std::uint32_t n);
};

}  // namespace sonora::tonaltrim
