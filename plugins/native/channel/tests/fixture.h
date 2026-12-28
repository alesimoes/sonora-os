// SPDX-License-Identifier: GPL-3.0-or-later
//
// Shared helpers of the AS Channel behaviour suite.
#pragma once

#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

#include "sonora/native/channel.h"
#include "sonora/native/processor.h"

namespace ch_test {

extern int g_failed;

#define CHECK(cond, ...)                                                         \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s  ", __FILE__, __LINE__, #cond); \
            std::fprintf(stderr, " " __VA_ARGS__);                               \
            std::fprintf(stderr, "\n");                                          \
            ++ch_test::g_failed;                                                 \
        }                                                                        \
    } while (0)

constexpr double kPi = 3.14159265358979323846;
constexpr double kFs = 48000.0;

struct Setting {
    std::uint32_t index;
    float value;
};
using Settings = std::vector<Setting>;
using Signal = std::vector<float>;

std::unique_ptr<sonora::native::Processor> make(const Settings& s, std::uint32_t channels = 1);

Signal sine(double seconds, double hz, double db);
// Constant magnitude, so a peak detector's static law is exact.
Signal square(double seconds, double hz, double db);
Signal concat(const Signal& a, const Signal& b);

// One channel. `events` carry offsets from the start of the signal; `key`
// feeds the side chain. Counts heap calls inside process() into *allocations.
Signal run(sonora::native::Processor& p, const Signal& in, std::uint32_t block = 128,
           const std::vector<sonora::native::ParamEvent>& events = {}, const Signal* key = nullptr,
           long* allocations = nullptr);
Signal run(const Settings& s, const Signal& in);

double to_db(double gain);
// RMS of the last quarter, out over in, in dB.
double level_change_db(const Signal& in, const Signal& out);
// The gain at `hz` once settled: a -30 dBFS sine through the settings.
double gain_at(const Settings& s, double hz);
// |out / in| in dB at sample i (square waves).
double gain_sample_db(const Signal& in, const Signal& out, std::size_t i);

void table_tests();
void eq_tests();
void dynamics_tests();
void routing_tests();
void controls_tests();

}  // namespace ch_test
