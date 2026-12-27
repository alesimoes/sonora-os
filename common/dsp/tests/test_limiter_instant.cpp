// SPDX-License-Identifier: GPL-3.0-or-later
//
// The zero-latency limiter: below the ceiling it is the identity with no
// delay, above it no sample passes the ceiling, and the gain comes back to
// unity after the release. With a hold a low tone is turned down, not bent; with
// true peak on, a sustained tone is under the ceiling between its samples too.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "check.h"
#include "sonora/dsp/limiter_instant.h"

namespace {

using sonora::dsp::InstantLimiter;

int test_identity_below_ceiling() {
    InstantLimiter lim;
    lim.prepare(48000.0, 2);
    lim.set_ceiling(0.5);
    CHECK(InstantLimiter::latency() == 0);
    for (int i = 0; i < 4800; ++i) {
        const float a = 0.4f * std::sin(0.05f * static_cast<float>(i));
        float frame[2] = {a, -a};
        lim.process_frame(frame);
        CHECK(frame[0] == a && frame[1] == -a);
    }
    return 0;
}

int test_ceiling_holds_and_recovers() {
    for (const bool linked : {true, false}) {
        InstantLimiter lim;
        lim.prepare(48000.0, 2);
        lim.set_ceiling(0.5);
        lim.set_release(0.01);
        lim.set_linked(linked);
        float worst = 0.0f;
        // A hot burst of a pseudo-random sequence, then a quiet tone.
        std::uint32_t seed = 12345u;
        for (int i = 0; i < 4800; ++i) {
            seed = seed * 1664525u + 1013904223u;
            const float x = (static_cast<float>(seed >> 8) / 8388608.0f - 1.0f) * 4.0f;
            float frame[2] = {x, -0.7f * x};
            lim.process_frame(frame);
            worst = std::fmax(worst, std::fmax(std::fabs(frame[0]), std::fabs(frame[1])));
        }
        CHECK(worst <= 0.5f);
        CHECK(lim.take_gain_reduction_db() < -6.0);
        float last = 0.0f;
        for (int i = 0; i < 48000; ++i) {
            float frame[2] = {0.1f, 0.1f};
            lim.process_frame(frame);
            last = frame[0];
        }
        CHECK(std::fabs(last - 0.1f) < 1e-6f);
    }
    return 0;
}

// What is left of `y` after its best-fitting sine of `w` radians a sample,
// over the sine, in dB.
double residue_db(const std::vector<float>& y, double w) {
    double ss = 0.0, sc = 0.0, cc = 0.0, ys = 0.0, yc = 0.0;
    for (std::size_t i = 0; i < y.size(); ++i) {
        const double s = std::sin(w * static_cast<double>(i)), c = std::cos(w * static_cast<double>(i));
        ss += s * s;
        sc += s * c;
        cc += c * c;
        ys += y[i] * s;
        yc += y[i] * c;
    }
    const double det = ss * cc - sc * sc, a = (ys * cc - yc * sc) / det, b = (yc * ss - ys * sc) / det;
    double left = 0.0, sine = 0.0;
    for (std::size_t i = 0; i < y.size(); ++i) {
        const double f = a * std::sin(w * static_cast<double>(i)) + b * std::cos(w * static_cast<double>(i));
        left += (y[i] - f) * (y[i] - f);
        sine += f * f;
    }
    return 10.0 * std::log10((left + 1e-30) / sine);
}

int test_hold_keeps_a_low_tone_a_tone() {
    const double w = 2.0 * 3.14159265358979323846 * 100.0 / 48000.0;
    double residue[2] = {0.0, 0.0};
    for (const bool hold : {false, true}) {
        InstantLimiter lim;
        lim.prepare(48000.0, 1);
        lim.set_ceiling(0.5);
        lim.set_release(0.005);
        if (hold) lim.set_hold(0.012);
        std::vector<float> tail;
        for (int i = 0; i < 48000; ++i) {
            float x = 0.889f * static_cast<float>(std::sin(w * i));  // 5 dB over
            lim.process_frame(&x);
            CHECK(std::fabs(x) <= 0.5f);
            if (i >= 24000) tail.push_back(x);
        }
        residue[hold ? 1 : 0] = residue_db(tail, w);
        // The hold delays the release, it does not stop it.
        float x = 0.1f;
        for (int i = 0; i < 9600; ++i) {
            x = 0.1f;
            lim.process_frame(&x);
        }
        CHECK(std::fabs(x - 0.1f) < 1e-5f);
    }
    std::printf("100 Hz, 5 dB over, release 5 ms: residue %.1f dB, held %.1f dB\n", residue[0], residue[1]);
    CHECK(residue[0] > -30.0);
    CHECK(residue[1] < -60.0);
    return 0;
}

// A tone at a quarter of the rate, sampled at 45 degrees: every sample is
// 0.7071 of the peak between them.
int test_true_peak_follows_a_sustained_tone() {
    for (const bool on : {false, true}) {
        InstantLimiter lim;
        lim.prepare(48000.0, 1);
        lim.set_ceiling(0.5);
        lim.set_release(0.05);
        lim.set_hold(0.012);
        lim.set_true_peak(on);
        float worst = 0.0f;
        for (int i = 0; i < 9600; ++i) {
            const int q = i % 4;
            float x = q < 2 ? 0.6f : -0.6f;
            lim.process_frame(&x);
            CHECK(std::fabs(x) <= 0.5f);
            if (i >= 4800) worst = std::fmax(worst, std::fabs(x));
        }
        CHECK(on ? worst < 0.36f : worst > 0.49f);
    }
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_identity_below_ceiling();
    failed += test_ceiling_holds_and_recovers();
    failed += test_hold_keeps_a_low_tone_a_tone();
    failed += test_true_peak_follows_a_sustained_tone();
    if (failed != 0) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::printf("dsp limiter_instant: all passed\n");
    return 0;
}
