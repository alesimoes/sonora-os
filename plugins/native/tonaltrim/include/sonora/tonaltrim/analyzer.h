// SPDX-License-Identifier: GPL-3.0-or-later
//
// The STFT analysis: a Hann-windowed frame of the newest N samples, its
// one-sided periodogram, summed into the 24 band powers. One frame per hop.
#pragma once

#include <complex>
#include <cstdint>
#include <vector>

#include "sonora/dsp/fft.h"
#include "sonora/rt.h"
#include "sonora/tonaltrim/bands.h"

namespace sonora::tonaltrim {

class Analyzer {
public:
    // Allocates: the window, the FFT plan and its scratch, the band table.
    bool prepare(double rate, std::uint32_t n);
    const BandTable& bands() const noexcept { return bands_; }
    std::uint32_t size() const noexcept { return n_; }

    // frame: the newest n samples, oldest first. power: kBands mean squares
    // (a full-scale sine reads 0.5 in its band, Parseval with the window's
    // power removed).
    void band_powers(const double* frame, double* power) noexcept SONORA_RT;

private:
    std::uint32_t n_ = 0;
    double scale_ = 0.0;
    BandTable bands_;
    dsp::RealFft fft_;
    std::vector<double> window_;
    std::vector<double> windowed_;
    std::vector<std::complex<double>> spectrum_;
    std::vector<double> periodogram_;
};

}  // namespace sonora::tonaltrim
