// SPDX-License-Identifier: GPL-3.0-or-later
//
// Shared helpers of the AS Resonance behaviour suite: seeded signals, a
// block-cutting render that counts heap calls and removes the latency, and
// the level of a frequency range.
#pragma once

#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

#include "sonora/native/processor.h"
#include "sonora/native/resonance.h"

namespace rs_test {

extern int g_failed;

#define CHECK(cond, ...)                                                         \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s  ", __FILE__, __LINE__, #cond); \
            std::fprintf(stderr, " " __VA_ARGS__);                               \
            std::fprintf(stderr, "\n");                                          \
            ++rs_test::g_failed;                                                 \
        }                                                                        \
    } while (0)

constexpr double kPi = 3.14159265358979323846;
constexpr double kFs = 48000.0;

using Signal = std::vector<double>;

struct Stereo {
    std::vector<float> l, r;  // r empty: one channel
};

struct Setting {
    std::uint32_t index;
    float value;
};
using Settings = std::vector<Setting>;

// Uniform white noise in +-1, seeded (xorshift).
Signal white(std::size_t n, std::uint32_t seed);
Signal tone(std::size_t n, double hz, double amplitude);
Signal mix(const Signal& a, double ga, const Signal& b, double gb);
Stereo both(const Signal& x);
Stereo stereo(const Signal& l, const Signal& r);

std::unique_ptr<sonora::native::Processor> make(const Settings& s, double fs = kFs, std::uint32_t channels = 2);
// The output for `in`, as long as `in` and with the reported latency taken
// off (the render runs on into silence for it). Counts heap calls inside
// process() into *allocations when given.
Stereo render(sonora::native::Processor& p, const Stereo& in, std::uint32_t block = 128, long* allocations = nullptr);
Stereo run(const Settings& s, const Stereo& in);

// Power in dB of x between two frequencies, over the samples from `from` on
// (the longest power of two that fits, Hann-windowed).
double level_db(const std::vector<float>& x, double lo_hz, double hi_hz, std::size_t from = 0, std::size_t length = 0);
double worst_difference(const std::vector<float>& a, const std::vector<float>& b);

void processor_tests();  // test_resonance.cpp
void stereo_tests();     // test_resonance_stereo.cpp

}  // namespace rs_test
