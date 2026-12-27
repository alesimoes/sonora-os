// SPDX-License-Identifier: GPL-3.0-or-later
//
// The strip's input trim and phase switch (ADR-0387): the packed word next
// to the filters', unity bit for bit, an exact flip, the trim's level, moves
// without a click, and the same output whatever the block size.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>

#include "check.h"
#include "sonora/dsp/track_filter_bank.h"
#include "sonora/dsp/track_input_stage.h"

namespace {

using namespace sonora::dsp;

std::vector<float> tone(std::uint32_t n) {
    std::vector<float> x(n);
    for (std::uint32_t i = 0; i < n; ++i) x[i] = static_cast<float>(0.4 * std::sin(0.013 * i));
    return x;
}

int test_word() {
    CHECK(pack_track_input(TrackInputParams{}) == 0);
    for (const bool invert : {false, true}) {
        for (const float db : {-24.0f, -3.05f, 0.0f, 0.05f, 6.5f, 24.0f}) {
            const TrackInputParams back = unpack_track_input(pack_track_input({db, invert}));
            CHECK_LE(std::fabs(back.trim_db - db), 1e-4, "trim round trip");
            CHECK(back.invert == invert);
        }
    }
    const float inf = std::numeric_limits<float>::infinity();
    CHECK(unpack_track_input(pack_track_input({inf, true})).trim_db == 0.0f);
    CHECK(unpack_track_input(pack_track_input({900.0f, false})).trim_db > 51.0f);
    // The two halves of the strip word never touch each other.
    TrackFilterParams f;
    f.hp_on = f.hp_steep = f.lp_on = f.lp_steep = true;
    f.hp_hz = 1e9f;
    f.lp_hz = 1e9f;
    const std::uint64_t filters = pack_track_filters(f);
    const std::uint64_t input = pack_track_input({-24.0f, true});
    CHECK((filters & input) == 0);
    CHECK(unpack_track_filters(filters | input) == unpack_track_filters(filters));
    CHECK(unpack_track_input(filters | input) == unpack_track_input(input));
    return 0;
}

int test_unity_flip_and_level() {
    const std::vector<float> dry = tone(4096);
    std::vector<float> x = dry;
    float* planes[1] = {x.data()};
    TrackInputStage s(48000.0);
    s.process(planes, 1, 4096);
    CHECK(std::memcmp(x.data(), dry.data(), x.size() * sizeof(float)) == 0);

    s.set_word(pack_track_input({0.0f, true}));
    s.snap();
    s.process(planes, 1, 4096);
    for (std::size_t i = 0; i < x.size(); ++i) CHECK(x[i] == -dry[i]);

    x = dry;
    s.set_word(pack_track_input({6.0f, false}));
    s.snap();
    s.process(planes, 1, 4096);
    for (std::size_t i = 0; i < x.size(); ++i) {
        CHECK_LE(std::fabs(x[i] - dry[i] * std::pow(10.0, 0.3)), 1e-6, "6 dB up");
    }

    // Back to unity: once the ramp has run, the planes pass untouched.
    s.set_word(0);
    s.process(planes, 1, 4096);
    x = dry;
    s.process(planes, 1, 4096);
    CHECK(std::memcmp(x.data(), dry.data(), x.size() * sizeof(float)) == 0);
    return 0;
}

// Flips and end-to-end trims every 1024 samples, cut in blocks of `block`.
std::vector<float> busy(std::uint32_t block) {
    std::vector<float> x = tone(16384);
    TrackInputStage s(48000.0);
    for (std::uint32_t at = 0; at < x.size();) {
        const std::uint32_t step = at / 1024;
        const bool invert = step % 2 == 1;
        s.set_word(pack_track_input({step % 3 == 2 ? 6.0f : -6.0f, invert}));
        const std::uint32_t len = std::min(block, (step + 1) * 1024 - at);
        float* planes[1] = {x.data() + at};
        s.process(planes, 1, len);
        at += len;
    }
    return x;
}

int test_moves() {
    const std::vector<float> a = busy(64);
    double worst = 0.0;
    for (std::size_t i = 1; i < a.size(); ++i) {
        worst = std::fmax(worst, std::fabs(static_cast<double>(a[i]) - a[i - 1]));
    }
    // Unsmoothed, a flip at the tone's peak steps by over 1.0.
    CHECK_LE(worst, 0.02, "largest step");
    for (const std::uint32_t block : {37u, 256u, 1024u}) {
        const std::vector<float> b = busy(block);
        CHECK(std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0);
    }
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_word();
    failed += test_unity_flip_and_level();
    failed += test_moves();
    if (failed == 0) std::printf("dsp_track_input_stage: all passed\n");
    return failed == 0 ? 0 : 1;
}
