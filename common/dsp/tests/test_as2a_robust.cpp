// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AS-2A audio path's robustness: finite output whatever the input, no
// subnormals after a burst, bit-exact reset, block-size independence, smooth
// GAIN and Limit changes, and the cost in a figure no machine moves (Newton
// passes per solve) with the time per sample printed, not asserted (the
// CPU class B bar is measured by the harness on the reference machine).
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

#include "as2a_util.h"
#include "check.h"

namespace {

using namespace as2a_test;
using sonora::dsp::As2aAudioPath;

std::vector<float> noise(int n, double rms, unsigned seed) {
    std::mt19937 g(seed);
    std::normal_distribution<double> d(0.0, rms);
    std::vector<float> x(static_cast<std::size_t>(n));
    for (float& v : x) v = static_cast<float>(d(g));
    return x;
}

int test_non_finite_input() {
    As2aAudioPath p;
    CHECK(p.prepare(48000.0, 4, 512));
    std::vector<float> x(2048, 0.1f), y(2048);
    x[100] = std::nanf("");
    x[200] = INFINITY;
    x[300] = -INFINITY;
    p.reset();
    p.process(x.data(), y.data(), 2048, nullptr, nullptr);
    for (float v : y) CHECK(std::isfinite(v));
    // A NaN in the cell's resistance is read as dark or shorted, never propagated.
    std::vector<float> sh(2048, std::nanf(""));
    p.process(x.data(), y.data(), 2048, sh.data(), nullptr);
    for (float v : y) CHECK(std::isfinite(v));
    return 0;
}

int test_hot_noise_stays_finite() {
    const int seconds = dsp_quick() ? 2 : 10;
    for (unsigned f : {1u, 4u}) {
        As2aAudioPath p;
        CHECK(p.prepare(48000.0, f, 512));
        // +24 dBFS rms (the input clamps at +36): far past what the primary of
        // T1 meets even at +20 dBu on the plan's scale.
        const std::vector<float> x = noise(48000 * (f == 1 ? seconds : 2), 16.0, 7);
        std::vector<float> y(x.size());
        p.reset();
        p.process(x.data(), y.data(), static_cast<int>(x.size()), nullptr, nullptr);
        float peak = 0.0f;
        for (float v : y) {
            CHECK(std::isfinite(v));
            peak = std::max(peak, std::fabs(v));
        }
        std::printf("hot noise %ux: peak %.2f units, restarts %llu, passes/solve %.2f\n", f, peak,
                    static_cast<unsigned long long>(p.restarts()), p.mean_passes());
        CHECK(peak < 40.0f);
    }
    // Sane programme: the solver never restarts.
    As2aAudioPath p;
    CHECK(p.prepare(48000.0, 1, 512));
    const std::vector<float> x = noise(48000, 0.1, 3);
    std::vector<float> y(x.size());
    p.reset();
    p.process(x.data(), y.data(), static_cast<int>(x.size()), nullptr, nullptr);
    CHECK(p.restarts() == 0);
    return 0;
}

int test_silence_after_a_burst_has_no_subnormals() {
    As2aAudioPath p;
    CHECK(p.prepare(48000.0, 1, 512));
    std::vector<float> x = noise(48000, 4.0, 11);
    x.resize(48000 * 6, 0.0f);
    std::vector<float> y(x.size());
    p.reset();
    p.process(x.data(), y.data(), static_cast<int>(x.size()), nullptr, nullptr);
    for (std::size_t i = 48000; i < y.size(); ++i) {
        CHECK(std::isfinite(y[i]));
        CHECK(std::fpclassify(y[i]) != FP_SUBNORMAL);
    }
    float tail = 0.0f;
    for (std::size_t i = y.size() - 4800; i < y.size(); ++i) tail = std::max(tail, std::fabs(y[i]));
    std::printf("tail after 5 s of silence: %.3e\n", tail);
    CHECK(tail < 1e-3f);
    return 0;
}

int test_reset_is_bit_exact() {
    for (unsigned f : {1u, 4u}) {
        As2aAudioPath p;
        CHECK(p.prepare(48000.0, f, 512));
        const std::vector<float> x = noise(24000, 0.5, 5);
        std::vector<float> a(x.size()), b(x.size()), sh(x.size(), 30e3f);
        p.reset();
        p.process(x.data(), a.data(), static_cast<int>(x.size()), sh.data(), nullptr);
        p.process(x.data(), b.data(), static_cast<int>(x.size()), sh.data(), nullptr);  // dirty the state
        p.reset();
        p.process(x.data(), b.data(), static_cast<int>(x.size()), sh.data(), nullptr);
        CHECK(std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0);
    }
    return 0;
}

int test_block_size_independence() {
    for (unsigned f : {1u, 4u}) {
        As2aAudioPath p;
        CHECK(p.prepare(48000.0, f, 512));
        const int n = 12000;
        const std::vector<float> x = noise(n, 0.3, 9);
        std::vector<float> sh(static_cast<std::size_t>(n));
        for (int i = 0; i < n; ++i) sh[static_cast<std::size_t>(i)] = 20e3f + 15e3f * std::sin(i * 0.001f);
        std::vector<float> ref(x.size()), tap_ref(x.size());
        p.reset();
        p.process(x.data(), ref.data(), n, sh.data(), tap_ref.data());
        for (int block : {1, 7, 64, 500, 512, 1000}) {
            std::vector<float> y(x.size()), tap(x.size());
            p.reset();
            for (int pos = 0; pos < n; pos += block) {
                const int m = std::min(block, n - pos);
                p.process(&x[static_cast<std::size_t>(pos)], &y[static_cast<std::size_t>(pos)], m,
                          &sh[static_cast<std::size_t>(pos)], &tap[static_cast<std::size_t>(pos)]);
            }
            CHECK(std::memcmp(ref.data(), y.data(), y.size() * sizeof(float)) == 0);
            CHECK(std::memcmp(tap_ref.data(), tap.data(), tap.size() * sizeof(float)) == 0);
        }
    }
    return 0;
}

// Largest sample-to-sample step of y over [from, to).
double max_step(const std::vector<float>& y, int from, int to) {
    double m = 0.0;
    for (int i = from; i < to; ++i)
        m = std::max(m, static_cast<double>(std::fabs(y[static_cast<std::size_t>(i)] - y[static_cast<std::size_t>(i - 1)])));
    return m;
}

int test_parameter_changes_do_not_click() {
    As2aAudioPath p;
    CHECK(p.prepare(48000.0, 1, 512));
    const int n = 48000, change = 24000;
    std::vector<float> x(static_cast<std::size_t>(n)), y(x.size());
    for (int i = 0; i < n; ++i) x[static_cast<std::size_t>(i)] = static_cast<float>(0.03 * std::sin(2.0 * kPi * i / 48.0));
    // GAIN 0 -> +24 dB in the middle: no step bigger than the final steady one.
    p.reset();
    p.process(x.data(), y.data(), change, nullptr, nullptr);
    p.set_output_gain_db(24.0f);
    p.process(&x[change], &y[change], n - change, nullptr, nullptr);
    const double during = max_step(y, change, change + 4800);
    const double steady = max_step(y, n - 960, n);
    std::printf("GAIN step: max step %.4f during, %.4f steady\n", during, steady);
    CHECK(during <= 1.05 * steady);
    // Limit switch open -> closed: the 10k moves over milliseconds; the step stays
    // within 10 % of the steady one.
    p.set_limit_closed(false);
    p.reset();
    p.set_output_gain_db(0.0f);
    p.reset();
    p.process(x.data(), y.data(), change, nullptr, nullptr);
    p.set_limit_closed(true);
    p.process(&x[change], &y[change], n - change, nullptr, nullptr);
    CHECK(max_step(y, change, n) <= 1.1 * max_step(y, 1000, change));
    return 0;
}

// Reported, not asserted: time per sample of eco and 4x, and the Newton cost.
void report_cost() {
    for (unsigned f : {1u, 4u}) {
        As2aAudioPath p;
        if (!p.prepare(48000.0, f, 128)) return;
        const int n = 48000;
        const std::vector<float> x = noise(n, 0.1, 1);
        std::vector<float> y(x.size());
        p.reset();
        const auto t0 = std::chrono::steady_clock::now();
        for (int pos = 0; pos < n; pos += 128)
            p.process(&x[static_cast<std::size_t>(pos)], &y[static_cast<std::size_t>(pos)], std::min(128, n - pos),
                      nullptr, nullptr);
        const auto t1 = std::chrono::steady_clock::now();
        const double ns = std::chrono::duration<double, std::nano>(t1 - t0).count() / n;
        std::printf("cost %ux: %.0f ns per sample (one channel, this machine, not asserted), %.2f Newton passes/solve\n", f,
                    ns, p.mean_passes());
    }
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_non_finite_input();
    failed += test_hot_noise_stays_finite();
    failed += test_silence_after_a_burst_has_no_subnormals();
    failed += test_reset_is_bit_exact();
    failed += test_block_size_independence();
    failed += test_parameter_changes_do_not_click();
    report_cost();
    if (failed != 0) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::printf("dsp as2a robust: all passed\n");
    return 0;
}
