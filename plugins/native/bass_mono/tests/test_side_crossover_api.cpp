// SPDX-License-Identifier: GPL-3.0-or-later
// Pins the public API of sonora/native/side_crossover.h, which the Finisher
// reuses: it must compile from the public include path alone, and the legs
// must sum to a unity-magnitude all-pass for every slope.
#include <cmath>
#include <cstdio>

#include "sonora/native/side_crossover.h"

namespace {

int g_failed = 0;
void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++g_failed;
    }
}

// Steady-state RMS gain of low + high for a sine, from the crossover alone.
double sum_gain(std::uint32_t slope, double hz, double fs) {
    sonora::native::bass_mono::SideCrossover x;
    x.set_slope(slope);
    x.set_freq(300.0, fs);
    x.reset();
    const double two_pi = 6.283185307179586;
    double in_pow = 0.0, out_pow = 0.0;
    const int n = static_cast<int>(fs);
    for (int i = 0; i < n; ++i) {
        const double s = std::sin(two_pi * hz * i / fs);
        double lo = 0.0, hi = 0.0;
        x.tick(s, lo, hi);
        if (i >= n / 2) {
            in_pow += s * s;
            const double y = lo + hi;
            out_pow += y * y;
        }
    }
    return std::sqrt(out_pow / in_pow);
}

}  // namespace

int main() {
    sonora::native::bass_mono::SideCrossover x;
    check(x.slope() == 1, "default slope is 1");
    x.set_slope(4);
    check(x.slope() == 4, "set_slope is read back");

    for (std::uint32_t slope = 0; slope <= 4; ++slope)
        for (const double hz : {60.0, 300.0, 2000.0}) {
            const double g = sum_gain(slope, hz, 48000.0);
            check(std::fabs(g - 1.0) < 0.01, "legs sum to unity magnitude");
        }
    return g_failed == 0 ? 0 : 1;
}
