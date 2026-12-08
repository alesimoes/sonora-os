// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Low Cut (ADR-0356 section 10): a 4th-order Butterworth high-pass.
//   1. response: -3.01 dB at the corner (+-0.1), <= -23 dB an octave under
//      it (24 dB/octave less the knee: -24.1 dB ideal), within 0.05 dB of
//      unity three octaves above, at 20, 30, 60 and 120 Hz, 44.1/48/96 kHz;
//   2. off: the output is the input, sample for sample;
//   3. toggled and swept on a 150 Hz sine: no click. A click is a step in
//      the signal's second difference; the bar is the steady sine's own
//      peak second difference times 1.1 (a ramp moves the level and phase
//      smoothly, a step does not);
//   4. non-finite frequency keeps the last one; the output stays finite.
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

#include "check.h"
#include "sonora/finisher/low_cut.h"

namespace fin = sonora::finisher;

namespace {

constexpr double kPi = 3.14159265358979323846;

double gain_db(double rate, double fc, double f) {
    fin::LowCut lc;
    if (!lc.prepare(rate, 1)) return 99.0;
    lc.reset(true, fc);
    const auto n = static_cast<std::size_t>(rate * 2.0);
    std::vector<float> x(n), y(n);
    for (std::size_t i = 0; i < n; ++i) x[i] = static_cast<float>(0.5 * std::sin(2.0 * kPi * f * i / rate));
    const float* in[1] = {x.data()};
    float* out[1] = {y.data()};
    lc.process(in, out, static_cast<std::uint32_t>(n));
    double sx = 0.0, sy = 0.0;
    for (std::size_t i = n / 2; i < n; ++i) {
        sx += static_cast<double>(x[i]) * x[i];
        sy += static_cast<double>(y[i]) * y[i];
    }
    return 10.0 * std::log10(sy / sx);
}

int test_response() {
    for (double rate : {44100.0, 48000.0, 96000.0})
        for (double fc : {20.0, 30.0, 60.0, 120.0}) {
            const double at = gain_db(rate, fc, fc), below = gain_db(rate, fc, fc / 2.0),
                         above = gain_db(rate, fc, fc * 8.0);
            std::printf("low cut %.0f Hz at %.0f Hz: %.2f dB at fc, %.2f dB at fc/2, %.3f dB at 8 fc\n", fc, rate,
                        at, below, above);
            CHECK(std::fabs(at + 3.01) <= 0.1);
            CHECK_LE(below, -23.0, "an octave under the corner (dB)");
            CHECK(std::fabs(above) <= 0.05);
        }
    return 0;
}

int test_off_is_identity() {
    fin::LowCut lc;
    CHECK(lc.prepare(48000.0, 2));
    lc.reset(false, 80.0);
    std::vector<float> a(4096), b(4096), oa(4096), ob(4096);
    for (std::size_t i = 0; i < a.size(); ++i) {
        a[i] = static_cast<float>(std::sin(0.01 * i));
        b[i] = static_cast<float>(std::cos(0.003 * i));
    }
    const float* in[2] = {a.data(), b.data()};
    float* out[2] = {oa.data(), ob.data()};
    lc.process(in, out, 4096);
    for (std::size_t i = 0; i < a.size(); ++i) CHECK(oa[i] == a[i] && ob[i] == b[i]);
    return 0;
}

// Runs a 150 Hz sine in 64-sample blocks; `change(block)` may move the
// filter. Returns the largest second difference after the first second.
template <typename F>
double peak_d2(F change) {
    constexpr double rate = 48000.0;
    fin::LowCut lc;
    if (!lc.prepare(rate, 1)) return 99.0;
    lc.reset(true, 30.0);
    const std::size_t n = 3 * 48000;
    std::vector<float> x(n), y(n);
    for (std::size_t i = 0; i < n; ++i) x[i] = static_cast<float>(0.5 * std::sin(2.0 * kPi * 150.0 * i / rate));
    for (std::size_t at = 0, k = 0; at < n; at += 64, ++k) {
        change(lc, k);
        const float* in[1] = {x.data() + at};
        float* out[1] = {y.data() + at};
        lc.process(in, out, 64);
    }
    double worst = 0.0;
    for (std::size_t i = 48000; i + 2 < n; ++i) worst = std::fmax(worst, std::fabs(y[i + 2] - 2.0 * y[i + 1] + y[i]));
    return worst;
}

int test_no_click() {
    const double steady = peak_d2([](fin::LowCut&, std::size_t) {});
    // Toggled off and on, and swept 30 -> 120 -> 20 Hz, one block's ramp per move.
    const double toggled = peak_d2([](fin::LowCut& lc, std::size_t k) {
        if (k == 1000) lc.set(false, 30.0, 64);
        if (k == 1500) lc.set(true, 30.0, 64);
    });
    const double swept = peak_d2([](fin::LowCut& lc, std::size_t k) {
        if (k >= 1000 && k < 1100) lc.set(true, 30.0 + 0.9 * (k - 1000), 64);
        if (k >= 1100 && k < 1200) lc.set(true, 120.0 - 1.0 * (k - 1100), 64);
    });
    std::printf("second difference peak: steady %.6f, toggled %.6f, swept %.6f\n", steady, toggled, swept);
    CHECK_LE(toggled, 1.1 * steady, "toggled: peak second difference");
    CHECK_LE(swept, 1.1 * steady, "swept: peak second difference");
    return 0;
}

int test_nonfinite() {
    fin::LowCut lc;
    CHECK(lc.prepare(48000.0, 1));
    lc.reset(true, 60.0);
    lc.set(true, std::numeric_limits<double>::quiet_NaN(), 64);
    std::vector<float> x(512, 0.25f), y(512);
    const float* in[1] = {x.data()};
    float* out[1] = {y.data()};
    lc.process(in, out, 512);
    for (float v : y) CHECK(std::isfinite(v));
    return 0;
}

}  // namespace

int main() {
    int failures = 0;
    failures += test_response();
    failures += test_off_is_identity();
    failures += test_no_click();
    failures += test_nonfinite();
    std::printf("finisher low cut: %d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
