// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sonora Tube Drive (neural) after a host's preroll: silence before the
// signal must only delay what is heard. A host runs blocks of silence
// through a plugin before the first real block (plugins/host chain.cpp, 512
// samples), so a render that depends on whether silence came first is a
// render no golden file can hold.
//
//   test_native_tubeneural_preroll
#include <string>

#include "support.h"

namespace {

using namespace sonora;
using namespace tubeneural_test;
namespace tn = native::tubeneural;

// A tone, a click and a burst of noise: steady, transient and wide-band.
std::vector<float> programme(double rate) {
    std::vector<float> x = sine(1000.0, rate, 0.25, static_cast<std::size_t>(rate * 0.3));
    x[x.size() / 3] += 0.5f;
    std::uint32_t seed = 4242u;
    for (std::size_t i = x.size() / 2; i < x.size() / 2 + 2000; ++i) {
        seed = seed * 1664525u + 1013904223u;
        x[i] += 0.2f * (static_cast<float>(seed >> 8) * (1.0f / 8388608.0f) - 1.0f);
    }
    return x;
}

double preroll_difference(double rate, std::size_t preroll) {
    const std::vector<float> x = programme(rate);
    std::vector<float> padded(preroll, 0.0f);
    padded.insert(padded.end(), x.begin(), x.end());
    auto a = make_loaded(rate, 2), b = make_loaded(rate, 2);
    if (!a || !b) return -1.0;
    const std::vector<float> plain = run(*a, x, 2);
    const std::vector<float> late = run(*b, padded, 2);
    const std::vector<float> tail(late.begin() + static_cast<std::ptrdiff_t>(preroll), late.end());
    return largest_difference(plain, tail);
}

// Exact wherever the silence is a whole number of the resampler pair's
// periods: every length at 48 kHz (no pair) and at 96 kHz (2:1), multiples of
// 147 samples at 44.1 and 88.2 kHz (147:160 and 147:80). Before the chain
// primed its second stage (amp chain.cpp, prime_down) this failed at every
// rate but 48 kHz: the network idles at 1.3e-3, and the stage met that as a
// step when the stream started.
//
// Any other length at 44.1 and 88.2 kHz moves where the signal falls on the
// 48 kHz grid the network runs on, and a network is not linear: what it does
// to a click or to noise above the pair's passband differs by about 0.016
// here. That is the period of the rate conversion, not state left behind; it
// is printed, not held.
int test_silence_first_only_delays() {
    struct Case {
        double rate;
        std::size_t preroll;
        bool whole_periods;
    };
    const Case cases[] = {
        {48000.0, 128, true}, {48000.0, 512, true}, {48000.0, 640, true}, {96000.0, 128, true},
        {96000.0, 512, true}, {96000.0, 640, true}, {44100.0, 147, true}, {44100.0, 588, true},
        {88200.0, 147, true}, {88200.0, 588, true}, {44100.0, 512, false}, {88200.0, 512, false},
    };
    int bad = 0;
    for (const Case& c : cases) {
        const double d = preroll_difference(c.rate, c.preroll);
        std::printf("tubeneural: %.0f Hz, %zu samples of silence first: largest difference %.3g%s\n", c.rate,
                    c.preroll, d, c.whole_periods ? "" : " (not whole periods of the rate conversion: reported)");
        // 1e-5 is the golden files' own tolerance (quality.json golden_abs).
        if (d < 0.0 || (c.whole_periods && d > 1e-5)) ++bad;
    }
    CHECK(bad == 0);
    return 0;
}

}  // namespace

int main() {
    if (test_silence_first_only_delays() != 0) return 1;
    std::puts("native_tubeneural_preroll: ok");
    return 0;
}
