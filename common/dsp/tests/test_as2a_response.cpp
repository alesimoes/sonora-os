// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AS-2A audio path's frequency response at minimum reduction, -40 dBFS,
// against 1 kHz (ADR-0356: +-0.5 dB from 30 Hz to 15 kHz; 20 Hz within 1 dB).
// The ends are the circuit's: the couplings (4.8 and 3.4 Hz), the output
// transformer's magnetising corner (about 7 Hz, a stand-in core, sized
// against the ngspice study dist/simulacao/asa.py at its default 2:1 T2:
// -1.04 dB at 20 Hz, -0.46 dB at 30 Hz, -0.10 dB at 60 Hz; at 3200:600 with the
// study's 10 H halves it would read -5.0 dB at 20 Hz, so the iron is larger
// than the study's, see as2a_tubes.h) and the Miller pole at V1's grid. The
// 20 Hz bar is the ADR's 1 dB, not the study's own figure, which is a
// hundredth of a dB past it. Also the latency: measured, at every factor
// and rate, against the reported figure (ADR-0011 1.5).
#include <cmath>
#include <cstdio>
#include <vector>

#include "as2a_util.h"
#include "check.h"

namespace {

using namespace as2a_test;
using sonora::dsp::As2aAudioPath;

// Period in samples at 48 kHz, so each tone fits whole cycles in a window.
// lo_os is the lower bar at 4x. The top end is V1's grid: the Miller
// capacitance (148.7 pF) against the 68k || 100k source, 40.5 kOhm, is a pole
// at 26.4 kHz, and T1's leakage adds one at 60 kHz; analytically that is
// -0.46 dB at 8 kHz, -0.98 dB at 12 kHz, -1.66 dB at 16 kHz. Oversampled, the
// path reproduces that (measured -0.41 dB at 8 kHz at 4x). At 1x the pole's
// exp(-dt/tau) mapping is impulse-invariant, whose aliased tail lifts the top
// octave, so 1x reads flatter (-0.14 dB at 8 kHz) and its bars stay as they
// were. The oversampler's own passband is not the cause: its protected band
// runs to 0.4535 of the base rate with a 100 dB Kaiser half-band, flat to
// well within a hundredth of a dB at 16 kHz. NOTE ADR-0356's +-0.5 dB to
// 15 kHz is therefore not met by the published circuit's own 68k source into
// the Miller capacitance at 4x/8x (about -1.5 dB at 15 kHz); the 12 and 16 kHz
// bars here hold the circuit to its analytic value, not to the ADR, which
// needs an owner ruling (a 15 kHz point is not asserted against 0.5 dB).
struct Point {
    int period;
    double lo, hi;  // allowed dB against 1 kHz
    double lo_os;   // the lower bar at 4x
};
const Point kPoints[] = {
    {2400, -1.0, 0.2, -1.0},   // 20 Hz
    {1600, -0.6, 0.2, -0.6},   // 30 Hz
    {800, -0.3, 0.2, -0.3},    // 60 Hz
    {240, -0.2, 0.2, -0.2},    // 200 Hz
    {12, -0.3, 0.3, -0.3},     // 4 kHz
    {6, -0.4, 0.3, -0.6},      // 8 kHz
    {4, -0.6, 0.3, -1.2},      // 12 kHz
    {3, -0.8, 0.3, -1.9},      // 16 kHz
};

double gain_at(As2aAudioPath& p, int period) {
    const int settle = period * (period > 400 ? 3 : 40);
    const int measure = period * (period > 400 ? 3 : 40);
    return tone_gain_db(p, 1.0 / period, -40.0, settle, measure);
}

// Every point is measured and printed before any bar fails, so one miss does
// not hide the rest.
int test_response() {
    int failed = 0;
    for (unsigned f : {1u, 4u}) {
        As2aAudioPath p;
        CHECK(p.prepare(48000.0, f, 512));
        const double ref = gain_at(p, 48);
        for (const Point& pt : kPoints) {
            const double g = gain_at(p, pt.period) - ref;
            const double lo = f == 1 ? pt.lo : pt.lo_os;
            const bool ok = g >= lo && g <= pt.hi;
            std::printf("response %ux: %.0f Hz %+.2f dB (bar %+.1f .. %+.1f)%s\n", f, 48000.0 / pt.period, g, lo,
                        pt.hi, ok ? "" : "  FAIL");
            if (!ok) ++failed;
        }
    }
    CHECK(failed == 0);
    return 0;
}

// The lag at which `a` best matches `b` delayed, over 0..max_lag samples,
// and the energy left over there as a fraction of a's.
int best_lag(const std::vector<float>& a, const std::vector<float>& b, int from, int n, int max_lag,
             double& residual) {
    int best = 0;
    double best_err = 1e300, energy = 0.0;
    for (int i = from; i < from + n; ++i)
        energy += static_cast<double>(a[static_cast<std::size_t>(i)]) * a[static_cast<std::size_t>(i)];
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
    residual = energy > 0.0 ? best_err / energy : 1.0;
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
            // The search reaches past the reported figure (a fixed 64 stopped
            // short of 69 at 44.1 kHz and read 0), yet stays under the
            // signal's 441-sample period (100 Hz common fundamental at
            // 44.1 kHz) so the match is unique.
            const int max_lag = static_cast<int>(p.latency()) + 64;
            CHECK(max_lag < 2048);
            double residual = 1.0;
            const int lag = best_lag(y, ref, 2048, 4096, max_lag, residual);
            std::printf("latency %.0f Hz, %ux: reported %u, measured %d, residual %.4f\n", fs, f, p.latency(),
                        lag, residual);
            CHECK(static_cast<unsigned>(lag) == p.latency());
            // A copy of the eco output, not just the least bad lag: one sample
            // off leaves about 9 % of the energy at this signal's 3.1 kHz.
            CHECK(residual < 0.05);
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
