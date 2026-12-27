// SPDX-License-Identifier: GPL-3.0-or-later
//
// The network behind the reverb's spaces: lossless when frozen at any
// coupling, its halves separate at coupling 0, its lengths distinct primes,
// and a reset that forgets everything although it clears nothing.
#include "sonora/dsp/space_fdn.h"

#include <cmath>
#include <cstdint>
#include <cstdio>

#include "check.h"

using namespace sonora::dsp;

namespace {

constexpr double kFs = 48000.0;

void setup(SpaceFdn& f, double coupling, double swing) {
    std::uint32_t m[SpaceFdn::kLines];
    SpaceFdn::lengths_for(1.0, kFs, m);
    std::uint32_t top = 0;
    for (std::uint32_t v : m) top = v > top ? v : top;
    f.prepare(kFs, top);
    f.set_lengths(m, 0, true);
    f.set_coupling(coupling);
    f.set_swing(swing);
    f.set_decay(DecaySpec{}, 0);
}

// White noise in [-0.5, 0.5]: a linear congruential generator.
double noise(std::uint32_t& s) {
    s = s * 1664525u + 1013904223u;
    return s / 4294967296.0 - 0.5;
}

void feed(SpaceFdn& f, int samples, std::uint32_t seed) {
    double l, r;
    for (int i = 0; i < samples; ++i) f.tick(noise(seed), noise(seed), 0.0, l, r);
}

int test_lengths() {
    for (double fs : {44100.0, 48000.0, 192000.0}) {
        for (double scale : {0.35, 1.0, 1.6}) {
            std::uint32_t m[SpaceFdn::kLines];
            SpaceFdn::lengths_for(scale, fs, m);
            for (std::uint32_t i = 0; i < SpaceFdn::kLines; ++i) {
                for (std::uint32_t d = 2; d * d <= m[i]; ++d) CHECK(m[i] % d != 0);
                for (std::uint32_t j = 0; j < i; ++j) CHECK(m[i] != m[j]);
            }
        }
    }
    return 0;
}

int test_frozen_is_lossless() {
    for (double coupling : {0.0, 0.4, 0.7071}) {
        SpaceFdn f;
        setup(f, coupling, SpaceFdn::kMaxSwingSeconds);
        feed(f, 48000, 7u);
        double l, r;
        // The swing takes one control block to come to rest.
        for (std::uint32_t i = 0; i < 3 * SpaceFdn::kControl; ++i) f.tick(0.0, 0.0, 1.0, l, r);
        const double before = f.state_energy();
        CHECK(before > 0.0);
        std::uint32_t seed = 9u;
        for (int i = 0; i < 10 * 48000; ++i) f.tick(noise(seed), noise(seed), 1.0, l, r);  // and deaf
        CHECK_LE(std::fabs(10.0 * std::log10(f.state_energy() / before)), 1e-3, "frozen energy drift, dB");
    }
    return 0;
}

int test_halves() {
    SpaceFdn f;
    setup(f, 0.0, 0.0004);
    double own = 0.0, other = 0.0, l, r;
    for (int i = 0; i < 48000; ++i) {
        f.tick(i == 0 ? 1.0 : 0.0, 0.0, 0.0, l, r);
        own += l * l;
        other += r * r;
    }
    CHECK(own > 0.01);
    CHECK(other == 0.0);
    // Coupled, the late tail is as loud on the other side.
    setup(f, 0.5, 0.0004);
    own = other = 0.0;
    for (int i = 0; i < 72000; ++i) {
        f.tick(i == 0 ? 1.0 : 0.0, 0.0, 0.0, l, r);
        if (i < 24000) continue;
        own += l * l;
        other += r * r;
    }
    CHECK_LE(std::fabs(10.0 * std::log10(own / other)), 3.0, "late balance of the sides, dB");
    return 0;
}

int test_reset_forgets() {
    SpaceFdn used, fresh;
    setup(used, 0.4, 0.0004);
    setup(fresh, 0.4, 0.0004);
    feed(used, 30000, 3u);
    used.reset();
    fresh.reset();
    CHECK(used.state_energy() == 0.0);
    std::uint32_t a = 5u, b = 5u;
    double ul, ur, fl, fr;
    for (int i = 0; i < 20000; ++i) {
        const double x = noise(a), y = noise(b);
        used.tick(x, -x, 0.0, ul, ur);
        fresh.tick(y, -y, 0.0, fl, fr);
        CHECK(ul == fl && ur == fr);
    }
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_lengths();
    failed += test_frozen_is_lossless();
    failed += test_halves();
    failed += test_reset_forgets();
    if (failed != 0) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::printf("dsp space_fdn: all passed\n");
    return 0;
}
