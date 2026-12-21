// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Modern path runner against fake kernels (ADR-0356 section 11; plan
// finisher.role_rack S1):
//   - every path lands on the base's sample whatever its own latency (the
//     hand mix's buses were 66-76 samples off: a comb at 300-360 Hz);
//   - the sum of an aligned unity path with the base is +6.02 dB at
//     200-400 Hz, no comb notch;
//   - a path longer than the base fails prepare(), as do an unknown kernel
//     or parameter, and too many paths or stages;
//   - gain 0 leaves the base bit-identical, and the path sleeps;
//   - a kernel's NaN never reaches the sum;
//   - mono and stereo; any block size, larger than max_frames included;
//   - a gain change is a ramp, not a step.
#include <cmath>
#include <cstdio>
#include <string>

#include "check.h"
#include "fake_path_factory.h"
#include "path_fixture.h"

using namespace path_test;
namespace m = sonora::finisher::modern;

namespace {

constexpr std::uint32_t kBudget = 256;  // the Track core's latency at 48 kHz
constexpr std::uint32_t kMaxFrames = 512;

m::PathSet one_path(const std::string& kind, double level_db = 0.0) {
    m::PathSet set;
    m::PathSpec p;
    p.id = "test";
    p.level_db = level_db;
    p.stages.push_back(m::StageSpec{kind, {}});
    set.paths.push_back(p);
    return set;
}

bool prepare(m::PathRunner& r, const m::PathSet& set, std::uint32_t channels, std::string& error) {
    finisher_test::FakePathFactory f;
    return r.prepare(set, f, kRate, kMaxFrames, channels, kBudget, error);
}

int test_alignment_to_the_sample() {
    for (std::uint32_t lat : {0u, 1u, 66u, 70u, 76u, 255u, 256u}) {
        for (std::uint32_t ch : {1u, 2u}) {
            m::PathRunner r;
            std::string err;
            CHECK(prepare(r, one_path("fake.delay." + std::to_string(lat)), ch, err));
            CHECK(r.path_latency(0) == lat);
            r.set_gain(0, 1.0f);
            r.land_gains();
            Planar x = zeros(ch, 2048);
            for (auto& c : x) c[100] = 0.5f;
            const Planar y = render_sum(r, x, kBudget, 128);
            for (std::uint32_t c = 0; c < ch; ++c)
                for (std::size_t i = 0; i < y[c].size(); ++i) {
                    const float want = i == 100 + kBudget ? 1.0f : 0.0f;
                    if (y[c][i] != want) std::fprintf(stderr, "latency %u ch %u: y[%zu] = %g\n", lat, c, i, y[c][i]);
                    CHECK(y[c][i] == want);
                }
        }
    }
    return 0;
}

int test_no_comb_notch() {
    // 70 samples is the middle of the measured misalignment: misaligned,
    // the sum would notch at 343 Hz. Aligned, every tone doubles.
    for (double hz : {200.0, 250.0, 300.0, 343.0, 400.0}) {
        m::PathRunner r;
        std::string err;
        CHECK(prepare(r, one_path("fake.delay.70"), 2, err));
        r.set_gain(0, 1.0f);
        r.land_gains();
        const Planar x = sine(2, 16384, hz, 0.25);
        const Planar y = render_sum(r, x, kBudget, 256);
        // Exactly twice the base, sample by sample: +6.02 dB at every
        // frequency, so no notch anywhere, 200-400 Hz included.
        const Planar base = delayed(x, kBudget);
        for (std::size_t c = 0; c < 2; ++c)
            for (std::size_t i = 0; i < y[c].size(); ++i) CHECK(y[c][i] == 2.0f * base[c][i]);
    }
    return 0;
}

int test_refusals() {
    std::string err;
    {
        m::PathRunner r;
        CHECK(!prepare(r, one_path("fake.delay.257"), 2, err));
        CHECK(err.find("exceeds") != std::string::npos);
        CHECK(r.path_count() == 0);
    }
    {
        finisher_test::FakePathFactory f({"org.sonora.compressor"});
        m::PathRunner r;
        CHECK(!r.prepare(one_path("org.sonora.nothing"), f, kRate, kMaxFrames, 2, kBudget, err));
        CHECK(err.find("no kernel") != std::string::npos);
        m::PathSet bad = one_path("org.sonora.compressor");
        bad.paths[0].stages[0].params.push_back({"no_such_param", 1.0f});
        CHECK(!r.prepare(bad, f, kRate, kMaxFrames, 2, kBudget, err));
        CHECK(err.find("no_such_param") != std::string::npos);
    }
    {
        m::PathRunner r;
        m::PathSet seven;
        for (int i = 0; i < 7; ++i) seven.paths.push_back(one_path("fake.delay.0").paths[0]);
        CHECK(!prepare(r, seven, 2, err));
        m::PathSet deep = one_path("fake.delay.0");
        for (int i = 0; i < 6; ++i) deep.paths[0].stages.push_back(deep.paths[0].stages[0]);
        CHECK(!prepare(r, deep, 2, err));
        m::PathSet empty_path = one_path("fake.delay.0");
        empty_path.paths[0].stages.clear();
        CHECK(!prepare(r, empty_path, 2, err));
    }
    return 0;
}

int test_silent_is_the_base() {
    m::PathRunner r;
    std::string err;
    CHECK(prepare(r, one_path("fake.delay.30"), 2, err));
    r.set_gain(0, 0.0f);
    r.land_gains();
    CHECK(r.silent());
    const Planar x = noise(2, 8192, 0.5);
    CHECK(render_sum(r, x, kBudget, 200) == delayed(x, kBudget));
    return 0;
}

int test_nan_contained() {
    m::PathRunner r;
    std::string err;
    CHECK(prepare(r, one_path("fake.nan"), 2, err));
    r.set_gain(0, 1.0f);
    r.land_gains();
    const Planar x = noise(2, 4096, 0.5);
    const Planar y = render_sum(r, x, kBudget, 128);
    CHECK(all_finite(y) && y == delayed(x, kBudget));
    return 0;
}

int test_block_size_independent() {
    m::PathSet set = one_path("fake.delay.66", -3.0);
    set.paths.push_back(one_path("fake.delay.200", -9.0).paths[0]);
    Planar ref;
    for (std::uint32_t block : {256u, 1u, 7u, 64u, 512u, 1000u, 4096u}) {
        m::PathRunner r;
        std::string err;
        CHECK(prepare(r, set, 2, err));
        r.set_gain(0, 0.7f);
        r.set_gain(1, 0.35f);
        r.land_gains();
        const Planar y = render_sum(r, noise(2, 12000, 0.5), kBudget, block);
        if (ref.empty()) ref = y;
        if (y != ref) std::fprintf(stderr, "block %u differs\n", block);
        CHECK(y == ref);
    }
    return 0;
}

int test_gain_change_is_a_ramp() {
    m::PathRunner r;
    std::string err;
    CHECK(prepare(r, one_path("fake.delay.0"), 1, err));
    r.set_gain(0, 0.0f);
    r.land_gains();
    Planar x = zeros(1, 4096);
    for (float& v : x[0]) v = 1.0f;
    Planar y = delayed(x, kBudget);
    const float* in[1] = {x[0].data()};
    for (std::size_t at = 0; at < 4096; at += 256) {
        if (at == 1024) r.set_gain(0, 1.0f);
        float* out[1] = {y[0].data() + at};
        const float* i1[1] = {in[0] + at};
        r.process(i1, out, 256);
    }
    double worst = 0.0;
    for (std::size_t i = 1024 + kBudget; i < 4096; ++i)
        worst = std::fmax(worst, std::fabs(static_cast<double>(y[0][i]) - y[0][i - 1]));
    CHECK_LE(worst, 1.0 / 256.0 + 1e-6, "largest step of a 0 -> 1 gain change");
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_alignment_to_the_sample();
    failed += test_no_comb_notch();
    failed += test_refusals();
    failed += test_silent_is_the_base();
    failed += test_nan_contained();
    failed += test_block_size_independent();
    failed += test_gain_change_is_a_ramp();
    if (failed == 0) std::printf("test_native_finisher_paths: pass\n");
    return failed == 0 ? 0 : 1;
}
