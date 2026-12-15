// SPDX-License-Identifier: GPL-3.0-or-later
//
// Magnitude spectra of a stretch of audio for the note analysis (ADR-0381
// §1.2): Hann window, zero-padded to twice the next power of two so a lookup
// between bins is close, magnitudes square-root compressed (distortion's
// dense partials would otherwise swamp the weaker harmonics).
#pragma once

#include <cstddef>
#include <complex>
#include <cstdint>
#include <map>
#include <memory>
#include <vector>

#include "gl_audio.h"
#include "sonora/dsp/fft.h"

namespace sonora::analyze::guitar_layer {

struct Spectrum {
    std::vector<double> mag;   // compressed, bins 0..n/2
    double bin_hz = 1.0;
    // Linear between bins; 0 past the top.
    double at(double hz) const;
    // Mean of `mag` over [lo_hz, hi_hz).
    double mean(double lo_hz, double hi_hz) const;
};

// Keeps one FFT per size; not shared between threads.
class SpectrumMaker {
public:
    // Samples [first, last) of `m`; an empty or too short stretch gives an
    // empty spectrum.
    void make(const Mono& m, std::size_t first, std::size_t last, Spectrum& out);

private:
    dsp::RealFft& fft(std::uint32_t n);
    std::map<std::uint32_t, std::unique_ptr<dsp::RealFft>> ffts_;
    std::vector<double> frame_;
    std::vector<std::complex<double>> bins_;
};

}  // namespace sonora::analyze::guitar_layer
