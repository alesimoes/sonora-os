// SPDX-License-Identifier: GPL-3.0-or-later
//
// The spectral frames the Seat features read (ADR-0312 §2): a Hann-windowed
// 4096-point STFT with a hop of 2048 samples, its bin powers summed into
//   - 21 third-octave bands, centres 1000 * 2^((k-10)/3) Hz for k = 0..20
//     (99 Hz .. 10.1 kHz, the top band's edge at 11.3 kHz: the plan's
//     "100 Hz-12 kHz" to the nearest whole band);
//   - ERB bands across 1-5 kHz, one ERB wide (B. R. Glasberg and B. C. J.
//     Moore, "Derivation of auditory filter shapes from notched-noise data",
//     Hearing Research 47, 1990: ERB-number = 21.366 log10(4.368 f/kHz + 1));
//   - the 5-10 kHz power (sibilance) and the frame's total power.
// One frame grid, so the loudness series and the voiced mask index the same
// frames. Offline only; allocates.
#pragma once

#include <complex>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "sonora/dsp/fft.h"

namespace sonora::analyze::vocalglue {

constexpr std::uint32_t kSeatFrame = 4096;
constexpr std::uint32_t kSeatHop = 2048;
constexpr int kThirdBands = 21;

struct BandFrames {
    std::size_t frames = 0;
    int erb_count = 0;
    std::vector<float> third;  // frames * kThirdBands, power
    std::vector<float> erb;    // frames * erb_count, power
    std::vector<float> hf;     // 5-10 kHz power per frame
    std::vector<float> total;  // power per frame, all bins
};

class BandAnalyzer {
public:
    bool prepare(double rate);
    int erb_count() const { return static_cast<int>(erb_lo_.size()); }
    static double third_centre_hz(int band);
    // frames = (n - kSeatFrame) / kSeatHop + 1, or 0 when n is shorter than a frame.
    void analyze(const std::vector<float>& x, BandFrames& out);
    static std::size_t frames_of(std::size_t n) { return n < kSeatFrame ? 0 : (n - kSeatFrame) / kSeatHop + 1; }

private:
    dsp::RealFft fft_;
    double rate_ = 48000.0;
    std::vector<double> window_;
    std::vector<double> time_;
    std::vector<std::complex<double>> spec_;
    std::vector<std::uint32_t> third_lo_, third_hi_;  // bin ranges [lo, hi)
    std::vector<std::uint32_t> erb_lo_, erb_hi_;
    std::uint32_t hf_lo_ = 0, hf_hi_ = 0;
};

}  // namespace sonora::analyze::vocalglue
