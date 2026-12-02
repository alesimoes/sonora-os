// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AS-2A side chain's real-time hygiene: ten seconds of noise at every
// level stay finite and bounded; a non-finite input is silence; no
// subnormal values after the signal stops; reset restores a fresh object
// bit for bit; the result does not depend on the block size.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>

#include "as2a_sidechain_rig.h"
#include "check.h"

namespace {

using as2a_rig::Noise;
using sonora::dsp::As2aSideChain;

constexpr double kFs = 48000.0;

As2aSideChain fresh(float pos, bool hp) {
    As2aSideChain sc;
    sc.prepare(kFs, 512, {});
    sc.set_peak_reduction(pos);
    sc.set_hp_150(hp);
    sc.reset();
    return sc;
}

struct Out {
    std::vector<float> shunt, gr, lamp;
    explicit Out(std::size_t n) : shunt(n), gr(n), lamp(n) {}
};

bool same_bits(const std::vector<float>& a, const std::vector<float>& b) {
    return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0;
}

bool bounded_and_normal(const Out& o) {
    for (std::size_t i = 0; i < o.shunt.size(); ++i) {
        const float s = o.shunt[i], g = o.gr[i], l = o.lamp[i];
        if (!std::isfinite(s) || !std::isfinite(g) || !std::isfinite(l)) return false;
        if (std::fpclassify(s) == FP_SUBNORMAL || std::fpclassify(g) == FP_SUBNORMAL ||
            std::fpclassify(l) == FP_SUBNORMAL) return false;
        if (s < 1.0f || s > 1.0e9f || g < 0.0f || g > 160.0f || l < 0.0f || l > 1.0f) return false;
    }
    return true;
}

// Ten seconds: 2.5 s each at 1 mV, 0.1 V, 10 V and 1 kV rms-ish, in 480
// sample blocks, the pot and the switch moved between segments.
int test_noise_stability() {
    As2aSideChain sc = fresh(1.0f, false);
    Noise rng(7u);
    const double levels[4] = {1e-3, 0.1, 10.0, 1000.0};
    const int block = 480;
    const long blocks_per_segment = static_cast<long>(2.5 * kFs) / block;
    std::vector<float> in(block);
    Out o(block);
    double lowest = 1e30, highest = 0.0;
    for (int seg = 0; seg < 4; ++seg) {
        sc.set_peak_reduction(seg % 2 == 0 ? 1.0f : 0.4f);
        sc.set_hp_150(seg >= 2);
        sc.set_limit_closed(seg % 2 == 0);
        for (long b = 0; b < blocks_per_segment; ++b) {
            for (float& v : in) v = static_cast<float>(levels[seg] * rng.next());
            sc.process(in.data(), o.shunt.data(), block, o.gr.data(), o.lamp.data());
            CHECK(bounded_and_normal(o));
            for (int i = 0; i < block; ++i) {
                lowest = std::fmin(lowest, o.shunt[i]);
                highest = std::fmax(highest, o.shunt[i]);
            }
        }
        const auto& p = sc.probe();
        CHECK(std::isfinite(p.pentode_plate) && p.pentode_plate >= 0.0 && p.pentode_plate <= 220.0);
        CHECK(std::isfinite(p.screen) && p.screen >= 5.0 && p.screen <= 300.0);
        CHECK(std::isfinite(p.cathode) && p.cathode >= 0.0 && p.cathode <= 50.0);
    }
    std::printf("  10 s of noise: cell resistance %.3g .. %.3g ohm, all finite\n", lowest, highest);
    // Then silence: the states decay without subnormals.
    std::vector<float> zero(block, 0.0f);
    for (long b = 0; b < static_cast<long>(20.0 * kFs) / block; ++b) {
        sc.process(zero.data(), o.shunt.data(), block, o.gr.data(), o.lamp.data());
        CHECK(bounded_and_normal(o));
    }
    const auto& p = sc.probe();
    for (double v : {p.wiper, p.triode_plate, p.pentode_grid, p.el_volts})
        CHECK(std::fpclassify(v) != FP_SUBNORMAL);
    return 0;
}

// NaN and infinity in are zero in: the same bits as a stream with zeros.
int test_non_finite_input() {
    As2aSideChain a = fresh(1.0f, false), b = fresh(1.0f, false);
    Noise rng(99u);
    const int n = 4800;
    std::vector<float> dirty(n), clean(n);
    for (int i = 0; i < n; ++i) dirty[i] = clean[i] = static_cast<float>(0.05 * rng.next());
    for (int i = 0; i < n; i += 97) {
        dirty[i] = std::numeric_limits<float>::quiet_NaN();
        clean[i] = 0.0f;
    }
    dirty[500] = std::numeric_limits<float>::infinity();
    clean[500] = 0.0f;
    dirty[501] = -std::numeric_limits<float>::infinity();
    clean[501] = 0.0f;
    Out oa(n), ob(n);
    a.process(dirty.data(), oa.shunt.data(), n, oa.gr.data(), oa.lamp.data());
    b.process(clean.data(), ob.shunt.data(), n, ob.gr.data(), ob.lamp.data());
    CHECK(same_bits(oa.shunt, ob.shunt) && same_bits(oa.gr, ob.gr) && same_bits(oa.lamp, ob.lamp));
    return 0;
}

// Reset after a long run, with the controls set again, is a new object.
int test_reset_bit_exact() {
    const int n = 24000;
    Noise rng(5u);
    std::vector<float> in(n);
    for (float& v : in) v = static_cast<float>(0.02 * rng.next());
    As2aSideChain used = fresh(0.3f, false);
    {
        Out o(n);
        used.process(in.data(), o.shunt.data(), n, o.gr.data(), o.lamp.data());
    }
    used.set_peak_reduction(0.8f);
    used.set_hp_150(true);
    used.reset();
    As2aSideChain base = fresh(0.8f, true);
    Out ou(n), ob(n);
    used.process(in.data(), ou.shunt.data(), n, ou.gr.data(), ou.lamp.data());
    base.process(in.data(), ob.shunt.data(), n, ob.gr.data(), ob.lamp.data());
    CHECK(same_bits(ou.shunt, ob.shunt) && same_bits(ou.gr, ob.gr) && same_bits(ou.lamp, ob.lamp));
    // And the run reduced something, so the comparison is not of silence.
    CHECK(ob.gr[n - 1] > 0.0f);
    return 0;
}

// Any block size gives the same bits (controls fixed over the run).
int test_block_independence() {
    const int n = 48000;
    Noise rng(3u);
    std::vector<float> in(n);
    for (float& v : in) v = static_cast<float>(0.03 * rng.next());
    As2aSideChain whole = fresh(1.0f, false);
    Out ref(n);
    whole.process(in.data(), ref.shunt.data(), n, ref.gr.data(), ref.lamp.data());
    CHECK(ref.gr[n - 1] > 0.5f);
    for (int block : {1, 7, 64, 480, 4800}) {
        As2aSideChain sc = fresh(1.0f, false);
        Out o(n);
        for (int at = 0; at < n; at += block) {
            const int m = block < n - at ? block : n - at;
            sc.process(in.data() + at, o.shunt.data() + at, m, o.gr.data() + at, o.lamp.data() + at);
        }
        CHECK(same_bits(o.shunt, ref.shunt) && same_bits(o.gr, ref.gr) && same_bits(o.lamp, ref.lamp));
    }
    return 0;
}

// Null meter outputs are allowed, and the cell sees the same drive.
int test_null_outputs() {
    const int n = 4800;
    Noise rng(11u);
    std::vector<float> in(n);
    for (float& v : in) v = static_cast<float>(0.03 * rng.next());
    As2aSideChain a = fresh(1.0f, false), b = fresh(1.0f, false);
    Out oa(n), ob(n);
    a.process(in.data(), oa.shunt.data(), n, oa.gr.data(), oa.lamp.data());
    b.process(in.data(), ob.shunt.data(), n, nullptr, nullptr);
    CHECK(same_bits(oa.shunt, ob.shunt));
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_noise_stability();
    failed += test_non_finite_input();
    failed += test_reset_bit_exact();
    failed += test_block_independence();
    failed += test_null_outputs();
    if (failed != 0) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::printf("dsp as2a_sidechain_robust: all passed\n");
    return 0;
}
