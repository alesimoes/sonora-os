// SPDX-License-Identifier: GPL-3.0-or-later
//
// The ValveStage contract (valve_stage.h, ADR-0357): latency measured
// against reported, the DC blocker, sample-rate and block-size
// independence, non-finite recovery, the Curve path's alias reduction,
// and the fake. Its process() runs under RTSan in the micro build.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "check.h"
#include "sonora/dsp/valve_stage.h"
#include "sonora/dsp/valve_stage_fake.h"
#include "valve_test_util.h"

namespace {

using sonora::dsp::FakeValveStage;
using sonora::dsp::ValveKind;
using sonora::dsp::ValveSolver;
using sonora::dsp::ValveStage;
using sonora::dsp::ValveStageConfig;

ValveStageConfig config(ValveKind k, ValveSolver s) {
    ValveStageConfig c;
    c.kind = k;
    c.solver = s;
    return c;
}

std::vector<float> run(ValveStage& st, std::vector<float> x, std::uint32_t block) {
    for (std::size_t i = 0; i < x.size(); i += block) {
        const std::size_t n = std::min<std::size_t>(block, x.size() - i);
        st.process(x.data() + i, static_cast<std::uint32_t>(n));
    }
    return x;
}

std::size_t argmax_abs(const std::vector<float>& y) {
    std::size_t at = 0;
    for (std::size_t i = 1; i < y.size(); ++i)
        if (std::fabs(y[i]) > std::fabs(y[at])) at = i;
    return at;
}

// A small impulse, so every path is linear, at every factor and rate:
// the peak lands exactly latency_samples() later (the Curve path at 1x
// adds ADAA's half sample, which may round the peak one sample late).
int test_latency_measured_equals_reported() {
    const std::vector<double> rates = dsp_quick() ? std::vector<double>{48000.0}
                                                  : std::vector<double>{44100.0, 48000.0, 96000.0};
    for (double fs : rates) {
        for (std::uint32_t f : {1u, 2u, 4u, 8u}) {
            for (ValveSolver s : {ValveSolver::Circuit, ValveSolver::Curve}) {
                ValveStage st(config(ValveKind::Pentode, s));
                CHECK(st.prepare(fs, 256, f));
                st.set_auto_level(false);
                st.reset();
                std::vector<float> x(2048, 0.0f);
                x[300] = 1e-3f;
                const std::size_t got = argmax_abs(run(st, x, 256)) - 300;
                const std::size_t want = st.latency_samples();
                const bool half = s == ValveSolver::Curve && f == 1;
                if (!(got == want || (half && got == want + 1))) {
                    std::fprintf(stderr, "fs %.0f x%u solver %d: measured %zu, reported %zu\n", fs, f,
                                 static_cast<int>(s), got, want);
                    return 1;
                }
            }
        }
    }
    return 0;
}

// An asymmetric operating point (bias) at high drive makes DC; none of
// it reaches the output once the blocker has settled.
int test_dc_blocker() {
    ValveStage st(config(ValveKind::Pentode, ValveSolver::Curve));
    CHECK(st.prepare(48000.0, 512, 2));
    st.set_bias(0.8);
    st.set_drive_db(18.0);
    st.reset();
    const std::vector<float> y = run(st, valve_test::sine(100.0, 0.5, 48000.0, 96000), 512);
    double mean = 0.0, rms = 0.0;
    for (std::size_t i = 48000; i < y.size(); ++i) {
        mean += y[i];
        rms += static_cast<double>(y[i]) * y[i];
    }
    mean /= 48000.0;
    rms = std::sqrt(rms / 48000.0);
    std::printf("dc blocker: mean %.3g re rms %.3g (%.1f dB)\n", mean, rms, valve_test::db(std::fabs(mean) / rms));
    CHECK_LE(valve_test::db(std::fabs(mean) / rms), -80.0, "output DC re RMS (dB)");
    // A held input decays to nothing through the blocker.
    std::vector<float> dc(96000, 0.05f);
    const std::vector<float> z = run(st, dc, 512);
    CHECK_LE(std::fabs(z.back()), 1e-6, "held input after 2 s");
    return 0;
}

// Small-signal gain and the harmonic profile do not depend on the rate.
int test_sample_rate_independence() {
    for (ValveKind k : {ValveKind::Triode, ValveKind::Pentode}) {
        double g0 = 0.0, h2_0 = 0.0, h3_0 = 0.0;
        bool first = true;
        for (double fs : {44100.0, 48000.0, 96000.0}) {
            ValveStage st(config(k, ValveSolver::Circuit));
            CHECK(st.prepare(fs, 512, 4));
            st.set_auto_level(false);
            st.reset();
            const auto n = static_cast<std::size_t>(fs);  // 1 s
            const std::size_t from = n / 2, len = n / 2;  // 500 whole cycles of 1 kHz
            const std::vector<float> lo = run(st, valve_test::sine(1000.0, 0.01, fs, n), 512);
            const double g = valve_test::db(valve_test::bin_amplitude(lo, from, len, 1000.0, fs) / 0.01);
            st.set_drive_db(12.0);
            st.reset();
            const std::vector<float> hi = run(st, valve_test::sine(1000.0, 0.125, fs, n), 512);
            const double a1 = valve_test::bin_amplitude(hi, from, len, 1000.0, fs);
            const double h2 = valve_test::db(valve_test::bin_amplitude(hi, from, len, 2000.0, fs) / a1);
            const double h3 = valve_test::db(valve_test::bin_amplitude(hi, from, len, 3000.0, fs) / a1);
            std::printf("%s @%.0f: gain %.3f dB, H2 %.2f dBc, H3 %.2f dBc\n",
                        k == ValveKind::Triode ? "triode" : "pentode", fs, g, h2, h3);
            if (first) {
                g0 = g, h2_0 = h2, h3_0 = h3, first = false;
                continue;
            }
            CHECK_LE(std::fabs(g - g0), 0.05, "gain change across rates (dB)");
            CHECK_LE(std::fabs(h2 - h2_0), 0.5, "H2 change across rates (dB)");
            CHECK_LE(std::fabs(h3 - h3_0), 0.5, "H3 change across rates (dB)");
        }
    }
    return 0;
}

// The same input in blocks of 1, 37 and 512, with a drive move and a bias
// move in flight, gives the same bits.
int test_block_size_independence() {
    for (ValveKind k : {ValveKind::Triode, ValveKind::Pentode}) {
        for (ValveSolver s : {ValveSolver::Circuit, ValveSolver::Curve}) {
            std::vector<float> ref;
            for (std::uint32_t block : {512u, 37u, 1u}) {
                ValveStageConfig c = config(k, s);
                c.supply_sag = true;
                ValveStage st(c);
                CHECK(st.prepare(48000.0, 512, 4));
                const std::vector<float> x = valve_test::sine(440.0, 0.3, 48000.0, 9600);
                std::vector<float> head = run(st, std::vector<float>(x.begin(), x.begin() + 4800), block);
                st.set_drive_db(20.0);
                st.set_bias(0.4);
                const std::vector<float> tail = run(st, std::vector<float>(x.begin() + 4800, x.end()), block);
                head.insert(head.end(), tail.begin(), tail.end());
                if (ref.empty()) {
                    ref = head;
                } else {
                    CHECK(head == ref);
                }
            }
        }
    }
    return 0;
}

// A NaN or Inf silences its block and restarts the stage: what follows is
// what a freshly reset stage makes of the same input.
int test_nonfinite_recovery() {
    for (float bad : {NAN, INFINITY, -INFINITY}) {
        ValveStageConfig c = config(ValveKind::Triode, ValveSolver::Circuit);
        c.supply_sag = true;
        ValveStage a(c), b(c);
        CHECK(a.prepare(48000.0, 256, 2));
        CHECK(b.prepare(48000.0, 256, 2));
        a.set_drive_db(12.0);
        b.set_drive_db(12.0);
        a.reset();
        b.reset();
        std::vector<float> x = valve_test::sine(300.0, 0.4, 48000.0, 256 * 8);
        std::vector<float> xb(x.begin() + 256 * 4, x.end());
        x[256 * 3 + 17] = bad;
        const std::vector<float> ya = run(a, x, 256);
        const std::vector<float> yb = run(b, xb, 256);
        CHECK(a.nonfinite_resets() == 1);
        for (std::size_t i = 256 * 3; i < 256 * 4; ++i) CHECK(ya[i] == 0.0f);
        for (std::size_t i = 0; i < yb.size(); ++i) CHECK(ya[256 * 4 + i] == yb[i]);
        for (float v : ya) CHECK(std::isfinite(v));
    }
    // Tiny inputs (the float subnormal edge) give finite, tiny output.
    ValveStage st(config(ValveKind::Pentode, ValveSolver::Curve));
    CHECK(st.prepare(48000.0, 64, 2));
    std::vector<float> tiny(4096, 1e-38f);
    for (float v : run(st, tiny, 64)) CHECK(std::isfinite(v) && std::fabs(v) < 1e-3f);
    return 0;
}

// The Curve (ADAA) path against the exact solve of the same device at the
// same factor, on the plan's alias tone at +12 dB of drive.
int test_curve_path_alias() {
    for (std::uint32_t f : {1u, 2u}) {
        double dbc[2] = {};
        for (ValveSolver s : {ValveSolver::Circuit, ValveSolver::Curve}) {
            ValveStage st(config(ValveKind::Pentode, s));
            CHECK(st.prepare(48000.0, 512, f));
            st.set_drive_db(12.0);
            st.reset();
            dbc[static_cast<int>(s)] = valve_test::alias_dbc(run(st, valve_test::sine(5000.0, 0.5, 48000.0, 28800), 512));
        }
        std::printf("pentode +12 dB, 5 kHz -6 dBFS @48k, x%u: exact %.1f dBc, ADAA %.1f dBc\n", f, dbc[0], dbc[1]);
        // Measured (2026-12-07): x1 exact -67.0, ADAA -77.5; x2 both at the
        // floor near -149. At 1x ADAA must win and meet the plan's eco bar
        // (<= -70 dBc at +12); at 2x it must not cost anything.
        if (f == 1) {
            CHECK_LE(dbc[1] - dbc[0], -6.0, "ADAA improvement over exact solve at 1x (dB)");
            CHECK_LE(dbc[1], -70.0, "ADAA alias at 1x, +12 dB (dBc)");
        } else {
            CHECK_LE(dbc[1], -120.0, "ADAA alias at 2x, +12 dB (dBc)");
        }
    }
    return 0;
}

// The fake keeps the real stage's level semantics and refusals.
int test_fake() {
    FakeValveStage fake(7);
    CHECK(!fake.prepare(48000.0, 64, 3));
    CHECK(!fake.prepare(48000.0, 64, 16));
    CHECK(fake.prepare(48000.0, 64, 4));
    CHECK(fake.latency_samples() == 7);
    fake.set_drive_db(6.0);
    CHECK(fake.gain() == 1.0);  // auto level on (the default): unity
    std::vector<float> x(64, 0.0f);
    x[3] = 0.5f;
    fake.process(x.data(), 64);
    CHECK(argmax_abs(x) == 10);
    CHECK(x[10] == 0.5f);
    sonora::dsp::ValveStageApi& api = fake;
    api.set_auto_level(false);  // auto level off: the drive is heard
    CHECK(!fake.auto_level());
    CHECK(std::fabs(valve_test::db(fake.gain()) - 6.0) < 1e-9);
    fake.reset();
    std::vector<float> y(64, 0.0f);
    y[3] = 0.5f;
    fake.process(y.data(), 64);
    CHECK(std::fabs(y[10] - 0.5f * static_cast<float>(fake.gain())) < 1e-6f);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_latency_measured_equals_reported();
    failed += test_dc_blocker();
    failed += test_sample_rate_independence();
    failed += test_block_size_independence();
    failed += test_nonfinite_recovery();
    failed += test_curve_path_alias();
    failed += test_fake();
    std::printf("%s (%d failed)\n", failed ? "FAIL" : "ok", failed);
    return failed ? 1 : 0;
}
