// SPDX-License-Identifier: GPL-3.0-or-later
//
// The track strip's high-pass and low-pass (ADR-0371): the response at the
// cutoff and a decade away, DC and Nyquist, stability across the range,
// bit-exact while out, click-free moves, and the same output whatever the
// host block size.
#include <algorithm>
#include <cmath>
#include <limits>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "check.h"
#include "sonora/dsp/math.h"
#include "sonora/dsp/track_filter_bank.h"

namespace {

using namespace sonora::dsp;

// Level in dB of a sine at f through `bank`, measured once settled.
double gain_db(TrackFilterBank& bank, double fs, double f) {
    const std::uint32_t settle = static_cast<std::uint32_t>(fs);   // 1 s
    const std::uint32_t measure = static_cast<std::uint32_t>(fs / 2);
    std::vector<float> buf(settle + measure);
    for (std::size_t i = 0; i < buf.size(); ++i) {
        buf[i] = static_cast<float>(0.5 * std::sin(2.0 * kPi * f * static_cast<double>(i) / fs));
    }
    float* planes[1] = {buf.data()};
    bank.process(planes, 1, static_cast<std::uint32_t>(buf.size()));
    double in = 0.0, out = 0.0;
    for (std::uint32_t i = settle; i < buf.size(); ++i) {
        const double x = 0.5 * std::sin(2.0 * kPi * f * static_cast<double>(i) / fs);
        in += x * x;
        out += static_cast<double>(buf[i]) * buf[i];
    }
    return 10.0 * std::log10(out / in);
}

TrackFilterBank engaged(double fs, bool high, bool steep, float hz) {
    TrackFilterBank bank(fs);
    TrackFilterParams p;
    if (high) {
        p.hp_on = true;
        p.hp_steep = steep;
        p.hp_hz = hz;
    } else {
        p.lp_on = true;
        p.lp_steep = steep;
        p.lp_hz = hz;
    }
    bank.set_target(p);
    bank.snap();
    return bank;
}

int test_cutoff() {
    for (const bool steep : {false, true}) {
        TrackFilterBank hp = engaged(48000.0, true, steep, 200.0f);
        CHECK_LE(std::fabs(gain_db(hp, 48000.0, 200.0) + 3.01), 0.5, "hp at cutoff");
        TrackFilterBank lp = engaged(48000.0, false, steep, 2000.0f);
        CHECK_LE(std::fabs(gain_db(lp, 48000.0, 2000.0) + 3.01), 0.5, "lp at cutoff");
    }
    return 0;
}

int test_decade() {
    for (const bool steep : {false, true}) {
        const double want = steep ? -80.0 : -40.0;
        TrackFilterBank hp = engaged(48000.0, true, steep, 200.0f);
        CHECK_LE(std::fabs(gain_db(hp, 48000.0, 20.0) - want), 1.5, "hp a decade below");
        // At 96 kHz the bilinear warp a decade above 1 kHz stays inside the bar.
        TrackFilterBank lp = engaged(96000.0, false, steep, 1000.0f);
        CHECK_LE(std::fabs(gain_db(lp, 96000.0, 10000.0) - want), 1.5, "lp a decade above");
        // The passband stays flat.
        TrackFilterBank flat = engaged(48000.0, true, steep, 80.0f);
        CHECK_LE(std::fabs(gain_db(flat, 48000.0, 1000.0)), 0.05, "hp passband");
    }
    return 0;
}

int test_dc_and_nyquist() {
    const std::uint32_t n = 48000;
    std::vector<float> dc(n, 0.5f), alt(n);
    for (std::uint32_t i = 0; i < n; ++i) alt[i] = (i & 1) != 0 ? -0.5f : 0.5f;
    for (const bool steep : {false, true}) {
        TrackFilterBank hp = engaged(48000.0, true, steep, 80.0f);
        std::vector<float> a = dc, b = alt;
        float* pa[1] = {a.data()};
        hp.process(pa, 1, n);
        CHECK_LE(std::fabs(a[n - 1]), 1e-4, "hp at DC");
        TrackFilterBank hp2 = engaged(48000.0, true, steep, 80.0f);
        float* pb[1] = {b.data()};
        hp2.process(pb, 1, n);
        CHECK_LE(std::fabs(std::fabs(b[n - 1]) - 0.5), 1e-3, "hp at Nyquist");
        TrackFilterBank lp = engaged(48000.0, false, steep, 12000.0f);
        a = dc;
        lp.process(pa, 1, n);
        CHECK_LE(std::fabs(a[n - 1] - 0.5), 1e-4, "lp at DC");
        TrackFilterBank lp2 = engaged(48000.0, false, steep, 12000.0f);
        b = alt;
        lp2.process(pb, 1, n);
        CHECK_LE(std::fabs(b[n - 1]), 1e-3, "lp at Nyquist");
    }
    return 0;
}

// Noise through both filters while their targets jump end to end every
// 10 ms, at every rate: nothing grows or goes non-finite.
int test_stable_over_range() {
    for (const double fs : {44100.0, 48000.0, 96000.0, 192000.0}) {
        TrackFilterBank bank(fs);
        std::uint32_t seed = 1;
        std::vector<float> buf(480);
        for (int round = 0; round < 400; ++round) {
            TrackFilterParams p;
            p.hp_on = p.lp_on = true;
            p.hp_steep = (round & 2) != 0;
            p.lp_steep = (round & 4) != 0;
            p.hp_hz = (round & 1) != 0 ? 2000.0f : 20.0f;
            p.lp_hz = (round & 1) != 0 ? 1000.0f : 20000.0f;
            bank.set_target(p);
            for (float& x : buf) {
                seed = seed * 1664525u + 1013904223u;
                x = static_cast<float>(static_cast<int32_t>(seed)) / 2147483648.0f;
            }
            float* planes[1] = {buf.data()};
            bank.process(planes, 1, static_cast<std::uint32_t>(buf.size()));
            for (const float y : buf) {
                CHECK(std::isfinite(y));
                CHECK_LE(std::fabs(y), 4.0, "bounded output");
            }
        }
    }
    return 0;
}

int test_off_is_bit_exact() {
    std::vector<float> l(4096), r(4096);
    for (std::size_t i = 0; i < l.size(); ++i) {
        l[i] = static_cast<float>(std::sin(0.001 * static_cast<double>(i * i)));
        r[i] = -l[i] * 0.25f;
    }
    const std::vector<float> l0 = l, r0 = r;
    TrackFilterBank bank(48000.0);
    float* planes[2] = {l.data(), r.data()};
    bank.process(planes, 2, 4096);
    CHECK(std::memcmp(l.data(), l0.data(), l.size() * sizeof(float)) == 0);
    CHECK(std::memcmp(r.data(), r0.data(), r.size() * sizeof(float)) == 0);
    CHECK(!bank.active());
    // In, then out: once the fade has run, the planes pass untouched again.
    TrackFilterParams p;
    p.hp_on = true;
    p.lp_on = true;
    bank.set_target(p);
    bank.process(planes, 2, 4096);
    bank.set_target(TrackFilterParams{});
    bank.process(planes, 2, 4096);
    CHECK(!bank.active());
    l = l0;
    r = r0;
    bank.process(planes, 2, 4096);
    CHECK(std::memcmp(l.data(), l0.data(), l.size() * sizeof(float)) == 0);
    CHECK(std::memcmp(r.data(), r0.data(), r.size() * sizeof(float)) == 0);
    return 0;
}

// A 100 Hz sine moves at most 0.0066 a sample; with every switch and a
// sweep across each range, the output may not step much more than that.
// Unsmoothed, a switch steps by up to the full 0.5.
int test_click_free() {
    const double fs = 48000.0;
    TrackFilterBank bank(fs);
    std::vector<float> buf(256);
    double phase = 0.0;
    float last = 0.0f;
    double worst = 0.0;
    for (int b = 0; b < 1200; ++b) {
        TrackFilterParams p;
        const int stage = b / 100;
        p.hp_on = stage == 1 || stage == 2 || stage == 3 || stage == 6;
        p.hp_hz = stage == 2 ? 2000.0f : stage == 3 ? 20.0f : 200.0f;
        p.hp_steep = stage >= 6;
        p.lp_on = stage >= 4 && stage != 7;
        p.lp_hz = stage == 5 ? 1000.0f : 20000.0f;
        p.lp_steep = stage == 8;
        bank.set_target(p);
        for (float& x : buf) {
            x = static_cast<float>(0.5 * std::sin(phase));
            phase += 2.0 * kPi * 100.0 / fs;
        }
        float* planes[1] = {buf.data()};
        bank.process(planes, 1, static_cast<std::uint32_t>(buf.size()));
        for (const float y : buf) {
            worst = std::fmax(worst, std::fabs(static_cast<double>(y) - last));
            last = y;
        }
    }
    CHECK_LE(worst, 0.02, "largest sample-to-sample step");
    return 0;
}

// The same targets, changed at the same frames, cut into different blocks:
// the same bits.
int test_block_size_independent() {
    const std::uint32_t total = 48000;
    std::vector<float> ref;
    for (const std::uint32_t block : {64u, 512u, 37u}) {
        TrackFilterBank bank(48000.0);
        std::vector<float> buf(total);
        for (std::uint32_t i = 0; i < total; ++i) {
            buf[i] = static_cast<float>(std::sin(0.05 * i) + 0.3 * std::sin(0.9 * i));
        }
        std::uint32_t at = 0;
        while (at < total) {
            TrackFilterParams p;
            p.hp_on = at >= 4096;
            p.hp_hz = at >= 20480 ? 400.0f : 120.0f;
            p.lp_on = true;
            p.lp_hz = at >= 28672 ? 3000.0f : 9000.0f;
            p.lp_steep = true;
            bank.set_target(p);
            // A target changes only on a 4096-frame line, which every block
            // size here crosses at its own frame; cut at those lines.
            const std::uint32_t line = (at / 4096 + 1) * 4096;
            const std::uint32_t len = std::min({block, total - at, line - at});
            float* planes[1] = {buf.data() + at};
            bank.process(planes, 1, len);
            at += len;
        }
        if (ref.empty()) {
            ref = buf;
        } else {
            CHECK(std::memcmp(ref.data(), buf.data(), total * sizeof(float)) == 0);
        }
    }
    return 0;
}

// A tone, then silence: the state decays to exact 0 (snapped below
// kStateFloor) instead of running through the denormal range.
int test_silence_reaches_zero_state() {
    for (const bool steep : {false, true}) {
        TrackFilterBank bank = engaged(48000.0, true, steep, 2000.0f);
        TrackFilterParams p;
        p.hp_on = p.lp_on = true;
        p.hp_steep = p.lp_steep = steep;
        p.hp_hz = 20.0f;
        p.lp_hz = 1000.0f;
        bank.set_target(p);
        bank.snap();
        std::vector<float> buf(4800);
        for (std::size_t i = 0; i < buf.size(); ++i) buf[i] = static_cast<float>(0.8 * std::sin(0.01 * i));
        float* planes[2] = {buf.data(), buf.data()};
        bank.process(planes, 1, 4800);
        CHECK(!bank.state_is_zero());
        bool reached = false;
        // The slowest section (20 Hz, Q 1.31) falls to 1e-30 in about 1.4 s;
        // left to decay it would need over ten times that to cross the
        // double denormal range. 5 s only passes with the snap.
        for (int b = 0; b < 50 && !reached; ++b) {
            std::fill(buf.begin(), buf.end(), 0.0f);
            bank.process(planes, 1, 4800);
            reached = bank.state_is_zero();
            for (const float y : buf) CHECK(y == 0.0f || std::fabs(y) >= std::numeric_limits<float>::min());
        }
        CHECK(reached);
    }
    return 0;
}

// The pack never casts an out-of-range or non-finite frequency.
int test_pack_clamps() {
    TrackFilterParams p;
    p.hp_hz = 1e30f;
    p.lp_hz = std::nanf("");
    const TrackFilterParams q = unpack_track_filters(pack_track_filters(p));
    CHECK(q.hp_hz > 100000.0f && q.lp_hz == 0.0f);
    return 0;
}

int test_pack_round_trip() {
    TrackFilterParams p;
    p.hp_on = true;
    p.hp_steep = true;
    p.hp_hz = 2000.0f;
    p.lp_on = false;
    p.lp_steep = true;
    p.lp_hz = 20000.0f;
    CHECK(unpack_track_filters(pack_track_filters(p)) == p);
    p.hp_hz = 80.25f;
    p.lp_hz = 1234.5f;
    const TrackFilterParams q = unpack_track_filters(pack_track_filters(p));
    CHECK(q.hp_hz == 80.25f && q.lp_hz == 1234.5f && q.lp_steep && !q.lp_on);
    CHECK(unpack_track_filters(pack_track_filters(TrackFilterParams{})) == TrackFilterParams{});
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_cutoff();
    failed += test_decade();
    failed += test_dc_and_nyquist();
    failed += test_stable_over_range();
    failed += test_off_is_bit_exact();
    failed += test_click_free();
    failed += test_block_size_independent();
    failed += test_pack_round_trip();
    failed += test_silence_reaches_zero_state();
    failed += test_pack_clamps();
    if (failed == 0) std::printf("dsp_track_filter: all passed\n");
    return failed == 0 ? 0 : 1;
}
