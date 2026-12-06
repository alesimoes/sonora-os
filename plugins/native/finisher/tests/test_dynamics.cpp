// SPDX-License-Identifier: GPL-3.0-or-later
//
// The gentle, programme-relative compressor.
//   1. a steady signal is not reduced: the threshold rides its own level;
//   2. bursts over the programme are held, by about what the law says and
//      never by more than the profile's (or the plugin's 6 dB) ceiling;
//   3. Dynamics at 0 is bit-exact identity;
//   4. the same signal 20 dB lower is treated alike (level independence);
//   5. the gain depends on the samples, not on how they were cut in blocks;
//   6. a fade-in is not mistaken for a burst;
//   7. glue role (ADR-0356): a 40 Hz burst, which the 80 Hz high-pass in
//      the detector all but removes, moves the reduction by less than 1 dB
//      where the same burst at 2 kHz is held; and a programme whose bursts
//      stay under -60 dBFS is not compressed at all.
#include <cmath>
#include <cstdio>
#include <vector>

#include "check.h"
#include "fin_signals.h"

using namespace fin_test;

namespace {

using Buf = std::vector<double>;

// White noise at `base`, with bursts `burst_db` higher for 200 ms each second.
Buf bursts(double seconds, double base, double burst_db, std::uint64_t seed = 9) {
    const auto n = static_cast<std::size_t>(seconds * kFs);
    Buf x(n);
    Rng rng(seed);
    const double k = std::pow(10.0, burst_db / 20.0);
    for (std::size_t i = 0; i < n; ++i) {
        const bool on = (i % 48000) >= 24000 && (i % 48000) < 33600;
        x[i] = base * rng.white() * (on ? k : 1.0);
    }
    return x;
}

struct Out {
    Buf y;
    double peak_gr = 0.0;  // deepest over the whole run
    double late_gr = 0.0;  // deepest over the last second
};

Out process(const Buf& x, const fin::DynamicsSpec& spec, double amount, std::uint32_t block = 128) {
    fin::Dynamics d;
    d.prepare(kFs, 1);
    d.set(spec, amount);
    Out o;
    o.y = x;
    std::size_t done = 0;
    while (done < x.size()) {
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(block, x.size() - done));
        double* row[1] = {o.y.data() + done};
        d.process(row, n);
        const double gr = d.take_peak_reduction_db();
        o.peak_gr = std::fmax(o.peak_gr, gr);
        if (done >= x.size() - 48000) o.late_gr = std::fmax(o.late_gr, gr);
        done += n;
    }
    return o;
}

fin::DynamicsSpec spec(double threshold, double ratio, double max_gr) {
    fin::DynamicsSpec s;
    s.threshold_db = threshold;
    s.ratio = ratio;
    s.attack_ms = 10.0;
    s.release_ms = 150.0;
    s.max_gr_db = max_gr;
    return s;
}

int test_steady_is_left_alone() {
    const Buf x = bursts(8.0, 0.1, 0.0);
    const Out o = process(x, spec(6.0, 2.0, 6.0), 1.0);
    std::printf("steady white noise, threshold +6 dB, 2:1: deepest reduction %.3f dB\n", o.peak_gr);
    CHECK_LE(o.peak_gr, 0.1, "steady signal: gain reduction");
    return 0;
}

int test_bursts_are_held() {
    // Programme power = 0.2 x burst + 0.8 x base. With +14 dB bursts that is
    // 7.6 dB over the base, so a burst stands 6.4 dB over the programme:
    // 3.4 dB over a +3 dB threshold, and at 3:1 that asks for 2.3 dB.
    const Buf x = bursts(10.0, 0.02, 14.0);
    const Out o = process(x, spec(3.0, 3.0, 6.0), 1.0);
    std::printf("+14 dB bursts, threshold +3 dB, 3:1: deepest reduction, last second %.2f dB (law: 2.3 dB)\n",
                o.late_gr);
    CHECK(o.late_gr > 1.6 && o.late_gr < 3.0);

    // A law that asks for far more is stopped at the ceiling.
    const Buf loud = bursts(10.0, 0.002, 34.0);
    const Out capped = process(loud, spec(0.0, 10.0, 4.0), 1.0);
    std::printf("+34 dB bursts, 10:1, profile ceiling 4 dB: deepest reduction %.3f dB\n", capped.peak_gr);
    CHECK(capped.peak_gr > 3.5);
    CHECK_LE(capped.peak_gr, 4.0, "profile ceiling");
    fin::Params p;
    p.profile.dynamics = spec(0.0, 10.0, 60.0);
    const Out plugin = process(loud, fin::sanitize(p).profile.dynamics, 1.0);
    std::printf("the same with a profile asking for 60 dB: deepest reduction %.3f dB\n", plugin.peak_gr);
    CHECK_LE(plugin.peak_gr, fin::kMaxGainReductionDb, "plugin ceiling");
    return 0;
}

int test_zero_is_identity() {
    const Buf x = bursts(4.0, 0.02, 20.0);
    const Out o = process(x, spec(0.0, 10.0, 6.0), 0.0);
    for (std::size_t i = 0; i < x.size(); ++i) CHECK(o.y[i] == x[i]);
    CHECK(o.peak_gr == 0.0);
    return 0;
}

int test_level_independent() {
    // 30 s: the freeze under -60 dBFS (glue role) is an absolute level, so
    // at the onset the envelope crosses it at a different sample for the two
    // levels and the 3 s programme memory carries that difference (3e-4 dB
    // after 8 s); after 30 s it has been forgotten and the bar is exact.
    const Buf x = bursts(30.0, 0.05, 14.0);
    Buf quiet = x;
    for (double& v : quiet) v *= 0.1;
    const Out a = process(x, spec(3.0, 3.0, 6.0), 1.0);
    const Out b = process(quiet, spec(3.0, 3.0, 6.0), 1.0);
    std::printf("level independence: %.4f dB against %.4f dB at -20 dB\n", a.late_gr, b.late_gr);
    CHECK_LE(std::fabs(a.late_gr - b.late_gr), 1e-6, "reduction, 20 dB apart");
    return 0;
}

int test_block_independent() {
    const Buf x = bursts(4.0, 0.02, 14.0);
    const Out ref = process(x, spec(3.0, 3.0, 6.0), 1.0, 128);
    for (std::uint32_t block : {1u, 7u, 129u, 4096u}) {
        const Out o = process(x, spec(3.0, 3.0, 6.0), 1.0, block);
        for (std::size_t i = 0; i < x.size(); ++i) CHECK(o.y[i] == ref.y[i]);
    }
    return 0;
}

int test_fade_in() {
    Buf x = bursts(6.0, 0.1, 0.0);
    for (std::size_t i = 0; i < 96000; ++i) x[i] *= static_cast<double>(i) / 96000.0;  // 2 s linear fade
    const Out o = process(x, spec(6.0, 2.0, 6.0), 1.0);
    std::printf("2 s fade-in: deepest reduction %.3f dB\n", o.peak_gr);
    CHECK_LE(o.peak_gr, 1.0, "fade-in: gain reduction");
    return 0;
}

// The base noise of `bursts` plus, in the burst window, a sine whose RMS is
// `burst_db` over the base's: same energy, different place in the spectrum.
Buf tone_bursts(double seconds, double base, double burst_db, double hz) {
    Buf x = bursts(seconds, base, 0.0);
    const double amp = base * std::sqrt(1.0 / 3.0) * std::pow(10.0, burst_db / 20.0) * std::sqrt(2.0);
    for (std::size_t i = 0; i < x.size(); ++i) {
        const bool on = (i % 48000) >= 24000 && (i % 48000) < 33600;
        if (on) x[i] += amp * std::sin(2.0 * 3.14159265358979323846 * hz * static_cast<double>(i) / kFs);
    }
    return x;
}

int test_glue_detector() {
    const Out low = process(tone_bursts(10.0, 0.02, 14.0, 40.0), spec(3.0, 3.0, 6.0), 1.0);
    const Out mid = process(tone_bursts(10.0, 0.02, 14.0, 2000.0), spec(3.0, 3.0, 6.0), 1.0);
    std::printf("+14 dB tone bursts: reduction at 40 Hz %.2f dB, at 2 kHz %.2f dB\n", low.late_gr, mid.late_gr);
    CHECK_LE(low.late_gr, 1.0, "40 Hz burst: reduction (80 Hz high-pass in the detector)");
    CHECK(mid.late_gr > 1.6);
    return 0;
}

int test_freeze_under_minus_60() {
    // Base -80 dBFS (mean power 3e-9), bursts 14 dB up: -66 dBFS, all under
    // the -60 dBFS freeze. The old floor (-90) compressed this.
    const Out quiet = process(bursts(10.0, 0.0001, 14.0), spec(3.0, 3.0, 6.0), 1.0);
    std::printf("bursts under -60 dBFS: deepest reduction %.4f dB\n", quiet.peak_gr);
    CHECK(quiet.peak_gr == 0.0);
    return 0;
}

// Through the core: the compressor sits after the FIR and reports there.
int test_in_the_core() {
    fin::FinisherCore core;
    CHECK(core.prepare(kFs, 2, fin::Quality::Live, fin::Variant::Master));
    fin::Params p = quiet_params();
    p.dynamics = 1.0;
    p.profile.dynamics = spec(3.0, 3.0, 6.0);
    core.set_params(p);
    const Buf b = bursts(10.0, 0.02, 14.0);
    Stereo x(b.size());
    for (std::size_t i = 0; i < b.size(); ++i) x.l[i] = x.r[i] = static_cast<float>(b[i]);
    Stereo y;
    double late = 0.0;
    run(core, x, y, [&](std::size_t done) {
        const double gr = core.dynamics().take_peak_reduction_db();
        if (done >= x.l.size() - 48000) late = std::fmax(late, gr);
    });
    std::printf("in the core: deepest reduction, last second %.2f dB\n", late);
    CHECK(late > 1.6 && late < 3.0);
    return 0;
}

}  // namespace

int main() {
    int r = 0;
    r = r != 0 ? r : test_steady_is_left_alone();
    r = r != 0 ? r : test_bursts_are_held();
    r = r != 0 ? r : test_zero_is_identity();
    r = r != 0 ? r : test_level_independent();
    r = r != 0 ? r : test_block_independent();
    r = r != 0 ? r : test_fade_in();
    r = r != 0 ? r : test_glue_detector();
    r = r != 0 ? r : test_freeze_under_minus_60();
    r = r != 0 ? r : test_in_the_core();
    if (r == 0) std::printf("test_native_finisher_dynamics: pass\n");
    return r;
}
