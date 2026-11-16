// SPDX-License-Identifier: GPL-3.0-or-later
//
// The zero-latency limiter: below the ceiling it is the identity with no
// delay, above it no sample passes the ceiling, and the gain comes back to
// unity after the release.
#include <cmath>
#include <cstdint>
#include <cstdio>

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

}  // namespace

int main() {
    int failed = 0;
    failed += test_identity_below_ceiling();
    failed += test_ceiling_holds_and_recovers();
    if (failed != 0) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::printf("dsp limiter_instant: all passed\n");
    return 0;
}
