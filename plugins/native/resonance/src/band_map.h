// SPDX-License-Identifier: GPL-3.0-or-later
//
// How the transform's bins are grouped for AS Resonance (ADR-0397 section 2):
// bands of 1/24 octave, and of one bin where 1/24 octave is less than that
// (under about 1.2 kHz at 48 kHz). A band's value is its mean power per bin,
// so the width changing along the axis is no step in a smooth spectrum.
#pragma once

#include <cstdint>
#include <vector>

#include "sonora/rt.h"

namespace sonora::native::resonance {

// A value read between two band centres, on a line over the bin axis.
struct Between {
    std::uint32_t band = 0;  // and band + 1
    double frac = 0.0;
};

class BandMap {
public:
    // Allocates. fft_size: a power of two. False when the rate leaves too few
    // bands to compare a band with its surroundings.
    bool prepare(double rate, std::uint32_t fft_size);

    std::uint32_t bands() const noexcept { return static_cast<std::uint32_t>(centre_.size()); }
    std::uint32_t first_bin(std::uint32_t b) const noexcept { return edge_[b]; }
    std::uint32_t end_bin(std::uint32_t b) const noexcept { return edge_[b + 1]; }
    double per_bin(std::uint32_t b) const noexcept { return inv_count_[b]; }  // 1 / bins
    double log2_hz(std::uint32_t b) const noexcept { return log2_hz_[b]; }
    double hz(std::uint32_t b) const noexcept;
    // The bands whose centres are within half an octave of band b's.
    std::uint32_t around_first(std::uint32_t b) const noexcept { return around_lo_[b]; }
    std::uint32_t around_last(std::uint32_t b) const noexcept { return around_hi_[b]; }
    // Where bin k (0 .. fft_size / 2) sits among the bands.
    const Between& at_bin(std::uint32_t k) const noexcept { return at_bin_[k]; }
    // The same for any frequency; not for the audio thread's inner loops.
    Between at_hz(double hz) const noexcept;

    static double read(const std::vector<double>& v, const Between& p) noexcept {
        return v[p.band] + (v[p.band + 1] - v[p.band]) * p.frac;
    }

private:
    Between between(double bin) const noexcept;
    double bin_hz_ = 1.0;
    std::vector<std::uint32_t> edge_;  // bands + 1 first bins
    std::vector<double> centre_;       // in bins
    std::vector<double> inv_count_, log2_hz_;
    std::vector<std::uint32_t> around_lo_, around_hi_;
    std::vector<Between> at_bin_;
};

}  // namespace sonora::native::resonance
