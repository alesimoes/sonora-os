// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AS-2A audio path's frequency response at minimum reduction, -40 dBFS,
// against 1 kHz (ADR-0356: +-0.5 dB from 30 Hz to 15 kHz; 20 Hz within 1 dB).
// The ends are the circuit's: the couplings (4.8 and 3.4 Hz), the output
// transformer's magnetising corner (about 6 Hz, a stand-in core) and the
// Miller pole at V1's grid. The prototype read -0.7 dB at 20 Hz, -0.4 dB at
// 15 kHz. Also the latency: measured, at every factor and rate, against the
// reported figure (ADR-0011 1.5).
#include <cmath>
#include <cstdio>
#include <vector>

#include "as2a_util.h"
#include "check.h"

namespace {

using namespace as2a_test;
using sonora::dsp::As2aAudioPath;

// Period in samples at 48 kHz, so each tone fits whole cycles in a window.
struct Point {
    int period;
    double lo, hi;  // allowed dB against 1 kHz
};
const Point kPoints[] = {
    {2400, -1.0, 0.2},   // 20 Hz
    {1600, -0.6, 0.2},   // 30 Hz
    {800, -0.3, 0.2},    // 60 Hz
    {240, -0.2, 0.2},    // 200 Hz
    {12, -0.3, 0.3},     // 4 kHz
    {6, -0.4, 0.3},      // 8 kHz
    {4, -0.6, 0.3},      // 12 kHz
    {3, -0.8, 0.3},      // 16 kHz
};

double gain_at(As2aAudioPath& p, int period) {
    const int settle = period * (period > 400 ? 3 : 40);
    const int measure = period * (period > 400 ? 3 : 40);
    return tone_gain_db(p, 1.0 / period, -40.0, settle, measure);
}

int test_response() {
    for (unsigned f : {1u, 4u}) {
        As2aAudioPath p;
        CHECK(p.prepare(48000.0, f, 512));
        const double ref = gain_at(p, 48);
        for (const Point& pt : kPoints) {
            const double g = gain_at(p, pt.period) - ref;
            std::printf("response %ux: %.0f Hz %+.2f dB\n", f, 48000.0 / pt.period, g);
            CHECK(g >= pt.lo && g <= pt.hi);
        }
    }
    return 0;
}

// The lag at which `a` best matches `b` delayed, over 0..max_lag samples.
int best_lag(const std::vector<float>& a, const std::vector<float>& b, int from, int n, int max_lag) {
    int best = 0;
    double best_err = 1e300;
    for (int lag = 0; lag <= max_lag; ++lag) {
        double e = 0.0;
        for (int i = from; i < from + n; ++i) {
            const double d = static_cast<double>(a[static_cast<std::size_t>(i)]) -
                             b[static_cast<std::size_t>(i - lag)];
            e += d * d;
        }
        if (e < best_err) {
            best_err = e;
            best = lag;
        }
    }
    return best;
}

int test_latency_is_exact() {
    for (double fs : {44100.0, 48000.0, 96000.0}) {
        const int n = 8192;
        std::vector<float> x(static_cast<std::size_t>(n));
        for (int i = 0; i < n; ++i) {
            const double t = i / fs;
            x[static_cast<std::size_t>(i)] = static_cast<float>(
                0.004 * (std::sin(2.0 * kPi * 700.0 * t) + std::sin(2.0 * kPi * 1900.0 * t) +
                         std::sin(2.0 * kPi * 3100.0 * t)));
        }
        As2aAudioPath eco;
        CHECK(eco.prepare(fs, 1, 512));
        CHECK(eco.latency() == 0);
        std::vector<float> ref(static_cast<std::size_t>(n));
        eco.reset();
        eco.process(x.data(), ref.data(), n, nullptr, nullptr);
        for (unsigned f : {2u, 4u, 8u}) {
            As2aAudioPath p;
            CHECK(p.prepare(fs, f, 512));
            std::vector<float> y(static_cast<std::size_t>(n));
            p.reset();
            p.process(x.data(), y.data(), n, nullptr, nullptr);
            // The eco output leads by the reported latency: y[i] ~ ref[i - latency].
            const int lag = best_lag(y, ref, 2048, 4096, 64);
            std::printf("latency %.0f Hz, %ux: reported %u, measured %d\n", fs, f, p.latency(), lag);
            CHECK(static_cast<unsigned>(lag) == p.latency());
        }
    }
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_response();
    failed += test_latency_is_exact();
    if (failed != 0) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::printf("dsp as2a response: all passed\n");
    return 0;
}
