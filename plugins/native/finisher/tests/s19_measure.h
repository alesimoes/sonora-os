// SPDX-License-Identifier: GPL-3.0-or-later
//
// Measurement helpers for the section 19 stage tests (ADR-0356; plan
// finisher.role_rack 11h, section 7): a stage driven block by block, its
// settled impulse response, the response of that at a frequency (a direct
// DFT sum, exact for a decayed IR), the click metric and the allocation
// counter. Header-only, one copy per test executable.
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdlib>
#include <new>
#include <vector>

#include "sonora/dsp/biquad.h"

namespace s19_test {

inline std::atomic<bool> g_counting{false};
inline std::atomic<long> g_allocations{0};

constexpr double kPi = 3.14159265358979323846;
constexpr std::uint32_t kBlock = 256;
using Planar = std::vector<std::vector<float>>;

// Drives `process(io, frames, block_index)` over x in place, in blocks.
template <class Process>
void run_blocks(Planar& x, Process&& process) {
    const std::size_t n = x[0].size();
    for (std::size_t at = 0, b = 0; at < n; at += kBlock, ++b) {
        const auto frames = static_cast<std::uint32_t>(std::min<std::size_t>(kBlock, n - at));
        float* io[2] = {x[0].data() + at, x[x.size() > 1 ? 1 : 0].data() + at};
        process(io, frames, b);
    }
}

// The settled impulse response: `settle` samples of silence first, so every
// 20 ms ramp is over before the impulse (`impulse[c]` is channel c's).
template <class Process>
Planar settled_ir(Process&& process, std::size_t length, std::size_t settle, const std::vector<float>& impulse) {
    Planar x(impulse.size(), std::vector<float>(settle + length, 0.0f));
    for (std::size_t c = 0; c < impulse.size(); ++c) x[c][settle] = impulse[c];
    run_blocks(x, process);
    for (auto& c : x) c.erase(c.begin(), c.begin() + static_cast<long>(settle));
    return x;
}

inline std::complex<double> dft_at(const std::vector<double>& h, double hz, double rate) {
    std::complex<double> sum = 0.0;
    const double w = -2.0 * kPi * hz / rate;
    for (std::size_t n = 0; n < h.size(); ++n) sum += h[n] * std::polar(1.0, w * static_cast<double>(n));
    return sum;
}
inline std::complex<double> dft_at(const std::vector<float>& h, double hz, double rate) {
    return dft_at(std::vector<double>(h.begin(), h.end()), hz, rate);
}

inline double db(double magnitude) { return 20.0 * std::log10(std::max(magnitude, 1e-30)); }

// The reference: a cascade of matched designs (dsp/biquad.h), the formula
// the stages are built from.
inline std::complex<double> matched(const sonora::dsp::FilterSpec& s, double hz, double rate) {
    return sonora::dsp::response(sonora::dsp::design_matched(s, rate), hz, rate);
}

// Log-spaced test frequencies from lo to hi.
inline std::vector<double> log_freqs(double lo, double hi, int n) {
    std::vector<double> f;
    for (int i = 0; i < n; ++i) f.push_back(lo * std::pow(hi / lo, static_cast<double>(i) / (n - 1)));
    return f;
}

inline Planar sine(double hz, double amp, std::size_t n, double rate, std::uint32_t channels, double phase = 0.0) {
    Planar x(channels, std::vector<float>(n));
    for (std::uint32_t c = 0; c < channels; ++c)
        for (std::size_t i = 0; i < n; ++i)
            x[c][i] = static_cast<float>(amp * std::sin(2.0 * kPi * hz * static_cast<double>(i) / rate + phase * c));
    return x;
}

// The click metric (as test_modern_tone_stage): the largest sample step of
// (out - in) on channel c in [from, to).
inline double max_step(const Planar& in, const Planar& out, std::size_t c, std::size_t from, std::size_t to) {
    double worst = 0.0;
    for (std::size_t i = std::max<std::size_t>(from, 1); i < to; ++i) {
        const double d1 = double(out[c][i]) - in[c][i], d0 = double(out[c][i - 1]) - in[c][i - 1];
        worst = std::max(worst, std::fabs(d1 - d0));
    }
    return worst;
}

inline bool finite_and_normal(const Planar& y) {
    for (const auto& c : y)
        for (float v : c)
            if (!std::isfinite(v) || std::fpclassify(v) == FP_SUBNORMAL) return false;
    return true;
}

}  // namespace s19_test

// One definition per executable: counts operator new while g_counting is set.
#define S19_COUNT_ALLOCATIONS                                                                                 \
    void* operator new(std::size_t n) {                                                                        \
        if (s19_test::g_counting.load(std::memory_order_relaxed))                                              \
            s19_test::g_allocations.fetch_add(1, std::memory_order_relaxed);                                   \
        if (void* p = std::malloc(n == 0 ? 1 : n)) return p;                                                   \
        throw std::bad_alloc();                                                                                \
    }                                                                                                          \
    void operator delete(void* p) noexcept { std::free(p); }                                                   \
    void operator delete(void* p, std::size_t) noexcept { std::free(p); }
