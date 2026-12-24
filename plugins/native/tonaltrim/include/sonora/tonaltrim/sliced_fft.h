// SPDX-License-Identifier: GPL-3.0-or-later
//
// A forward complex FFT that can be run a few thousand butterflies at a time
// (plan tonaltrim.match_mode, CPU class): the Match engine's 16384-point
// analysis and its FIR design would each be one 100+ us block as a single
// transform, over ADR-0011 3.5 class C's 150 us p99.9; sliced, no audio block
// carries more than a few tens of microseconds of it. Iterative radix-2
// decimation in time (Cooley-Tukey; the same algorithm as dsp/fft.h, whose run
// loop cannot be paused), in place, tables built in prepare(), no allocation
// afterwards. The result equals dsp::Fft::forward for any budget schedule.
#pragma once

#include <complex>
#include <cstdint>
#include <vector>

#include "sonora/rt.h"

namespace sonora::tonaltrim {

class SlicedFft {
public:
    // m: a power of two, at least 2. Allocates.
    bool prepare(std::uint32_t m);
    std::uint32_t size() const noexcept { return m_; }
    // Starts a transform: the next step() calls work on the data given to them.
    void begin() noexcept SONORA_RT;
    // Runs at most `budget` units (one bit-reversal swap test or one butterfly
    // each) of the in-place forward FFT of d[0 .. m). True when finished.
    bool step(std::complex<double>* d, std::uint32_t budget) noexcept SONORA_RT;

private:
    std::uint32_t m_ = 0, log2m_ = 0;
    std::vector<std::uint32_t> rev_;
    std::vector<std::complex<double>> tw_;  // e^{-j 2 pi k / m}, k < m / 2
    bool reversed_ = false;
    std::uint32_t i_ = 0;      // bit-reversal position
    std::uint32_t stage_ = 1;  // butterflies span 2^stage_ points
    std::uint32_t b_ = 0;      // butterfly within the stage
};

}  // namespace sonora::tonaltrim
