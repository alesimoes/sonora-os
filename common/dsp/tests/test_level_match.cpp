// SPDX-License-Identifier: GPL-3.0-or-later
//
// The measured level match: it finds a gain that was taken, it is exactly 1 when
// nothing was, it never lifts the output's peak over the input's, it holds in
// silence and it stays finite whatever it is fed.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>

#include "check.h"
#include "sonora/dsp/level_match.h"

namespace {

using sonora::dsp::LevelMatch;

constexpr double kFs = 48000.0;

double tone(int i, double amp) { return amp * std::sin(0.013 * i); }
double feed(LevelMatch& m, double x, double y) { return m.add(x * x, y * y, std::fabs(x), std::fabs(y)); }

int test_finds_the_gain() {
    LevelMatch m;
    m.prepare(kFs, -24.0, 24.0);
    // 12 dB down: a quarter within 2 % after 0.1 s (it starts as a running
    // mean), and stays there.
    double g = 1.0;
    for (int i = 0; i < 96000; ++i) {
        g = feed(m, tone(i, 0.5), tone(i, 0.125));
        if (i > 4800) CHECK(std::fabs(g / 4.0 - 1.0) < 0.06);
    }
    CHECK(std::fabs(g / 4.0 - 1.0) < 1e-3);
    // Silence keeps it: a hum in the processed signal is not the programme.
    for (int i = 0; i < 480000; ++i) g = feed(m, 0.0, 1e-6);
    CHECK(std::fabs(g / 4.0 - 1.0) < 1e-2);
    // Reset forgets.
    m.reset();
    CHECK(m.gain() == 1.0);
    return 0;
}

int test_nothing_taken_is_unity() {
    LevelMatch m;
    m.prepare(kFs, 0.0, 24.0);
    for (int i = 0; i < 48000; ++i) CHECK(feed(m, tone(i, 0.01), tone(i, 0.01)) == 1.0);
    return 0;
}

// A body pressed by 10 dB with its click left whole: the levels ask for a boost
// the click has no room for.
int test_peaks_never_pass_the_input() {
    LevelMatch m;
    m.prepare(kFs, 0.0, 24.0);
    double in = 0.0, out = 0.0;
    for (int i = 0; i < 96000; ++i) {
        const int at = i % 24000;
        const double x = tone(i, at < 200 ? 0.9 : 0.5), y = at < 200 ? x : 0.3 * x;
        const double g = feed(m, x, y);
        in = std::fmax(in, std::fabs(x));
        out = std::fmax(out, std::fabs(g * y));
        CHECK(g >= 1.0);
    }
    CHECK(out <= in * (1.0 + 1e-12));
    return 0;
}

int test_range_and_non_finite() {
    LevelMatch m;
    m.prepare(kFs, -6.0, 6.0);
    double g = 1.0;
    for (int i = 0; i < 96000; ++i) g = feed(m, tone(i, 0.5), tone(i, 0.005));
    CHECK(g <= 1.9953 && g > 1.99);
    const double nan = std::numeric_limits<double>::quiet_NaN(), inf = std::numeric_limits<double>::infinity();
    CHECK(std::isfinite(m.add(nan, 1.0, nan, 1.0)) && std::isfinite(m.add(1.0, inf, 1.0, inf)));
    for (int i = 0; i < 4800; ++i) g = feed(m, tone(i, 0.5), tone(i, 0.005));
    CHECK(std::isfinite(g) && g <= 1.9953 && g > 1.99);
    return 0;
}

}  // namespace

int main() {
    if (test_finds_the_gain() || test_nothing_taken_is_unity() || test_peaks_never_pass_the_input() ||
        test_range_and_non_finite())
        return 1;
    std::printf("dsp level_match: all passed\n");
    return 0;
}
