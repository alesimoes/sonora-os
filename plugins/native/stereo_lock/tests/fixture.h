// SPDX-License-Identifier: GPL-3.0-or-later
//
// Shared helpers of the AS Stereo Lock behaviour suite: signals, rendering
// with sample-accurate events and a heap-call count, band splitting with
// the plugin's own crossovers, and band statistics.
#pragma once

#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

#include "sonora/native/processor.h"

namespace sl_test {

extern int g_failed;

#define CHECK(cond, ...)                                                         \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s  ", __FILE__, __LINE__, #cond); \
            std::fprintf(stderr, " " __VA_ARGS__);                               \
            std::fprintf(stderr, "\n");                                          \
            ++sl_test::g_failed;                                                 \
        }                                                                        \
    } while (0)

constexpr double kPi = 3.14159265358979323846;
// The plugin's default crossovers.
extern const double kDefaultXovers[5];

struct Stereo {
    std::vector<float> l, r;
    std::size_t size() const { return l.size(); }
};

struct Setting {
    std::uint32_t index;
    float value;
};
using Settings = std::vector<Setting>;

struct Ev {
    std::uint64_t frame;
    std::uint32_t index;
    float value;
};

std::unique_ptr<sonora::native::Processor> make(const Settings& s, double fs, std::uint32_t channels = 2);
// Blocks of `block` frames (not a multiple of the control block); counts
// heap calls inside process() into *allocations when given.
Stereo render(sonora::native::Processor& p, const Stereo& in, const std::vector<Ev>& events = {},
              std::uint32_t block = 100, long* allocations = nullptr);

// Uniform white noise, independent per call (xorshift, seeded).
std::vector<double> white(std::size_t n, std::uint32_t seed);
// Band `band` of x through a six-band bank at `xovers` (the plugin's split).
std::vector<double> band_of(const std::vector<double>& x, double fs, std::uint32_t band,
                            const double* xovers = kDefaultXovers);
Stereo to_stereo(const std::vector<double>& l, const std::vector<double>& r);

struct BandStats {
    double pl = 0.0, pr = 0.0, plr = 0.0;
    double balance_db() const;
    double correlation() const;
    double side() const { return 0.25 * (pl + pr - 2.0 * plr); }
};
// Mean squares of band `band` of a stereo signal over [from, to).
BandStats band_stats(const Stereo& s, double fs, std::uint32_t band, std::size_t from, std::size_t to,
                     const double* xovers = kDefaultXovers);

bool all_finite_normal(const Stereo& s);
double db(double power_ratio);

// The processor-level areas (test_stereo_lock.cpp) and the band-level ones
// (test_stereo_lock_bands.cpp).
void processor_tests();
void band_tests();
// v2 (ADR-0388): test_stereo_lock_law.cpp, _comp.cpp and _monitor.cpp.
void law_tests();
void compress_tests();
void monitor_tests();

}  // namespace sl_test
