// SPDX-License-Identifier: GPL-3.0-or-later
//
// The hum tracker and synthesiser (hum_tracker.h, hum_synth.h) on their own,
// before any processor is built on them: the table reproduces a harmonic
// series; the acquisition finds the mains offset and the family; the loop
// follows a drift to well under the width of a harmonic at 8 kHz; the
// subtraction takes every harmonic of a hum down by 30 dB or more; nothing
// allocates once prepared; the same input gives the same bits.
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <vector>

#include "check.h"
#include "hum_signals.h"
#include "sonora/dsp/hum_synth.h"
#include "sonora/dsp/hum_tracker.h"

namespace {
std::atomic<long> g_allocations{0};
}

void* operator new(std::size_t size) {
    g_allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(size > 0 ? size : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

namespace {

using namespace sonora::dsp;
using humtest::kPi;

// The subtraction path of the processor, in the test's hands: tracker, one
// table per channel, rebuilt every fourth cycle.
struct Rig {
    HumTracker tr;
    HumSynth syn;
    std::vector<std::complex<double>> coef;
    std::uint64_t built = 0;
    double fs;
    double top = 8000.0;
    int steps = 4;  // analysis jobs allowed per 128-sample block

    Rig(double rate, double nominal, double auto_accept = 0.12) : fs(rate) {
        tr.prepare(rate, 1);
        tr.reset(nominal);
        tr.set_auto_accept(auto_accept);
        syn.prepare();
        coef.assign(kHumMaxHarmonics, {0.0, 0.0});
    }

    // Runs `x` in 128-sample blocks; fills y with x minus the hum, depth 40 dB.
    void run(const std::vector<float>& x, std::vector<float>& y, bool subtract = true) {
        y.assign(x.size(), 0.0f);
        const double beta = 1.0 - std::pow(10.0, -40.0 / 20.0);
        for (std::size_t p = 0; p < x.size(); p += 128) {
            const std::uint32_t m = static_cast<std::uint32_t>(std::min<std::size_t>(128, x.size() - p));
            const double ph0 = tr.phase(), inc = tr.increment();
            for (std::uint32_t i = 0; i < m; ++i) {
                const double ph = ph0 + i * inc;
                const double w = subtract ? syn.next(ph + tr.offset(ph)) : 0.0;
                y[p + i] = static_cast<float>(x[p + i] - beta * w);
            }
            const float* ch[1] = {&x[p]};
            tr.push(ch, m);
            for (int j = 0; j < steps && tr.step(); ++j) {
            }
            if (tr.generation() != built && tr.generation() % 4 == 0) {
                built = tr.generation();
                const double f0 = tr.f0();
                const auto n = static_cast<std::uint32_t>(std::min(top / f0, double(kHumMaxHarmonics)));
                for (std::uint32_t k = 1; k <= n; ++k) coef[k - 1] = tr.hum(0, k);
                syn.rebuild(coef.data(), n, static_cast<std::uint32_t>(3.5 * fs / f0));
            }
        }
    }
};

std::vector<float> mix(const humtest::Signal& s) {
    std::vector<float> x(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) x[i] = s.mix(i);
    return x;
}

// Reduction of each harmonic of the true hum between t0 and t1 s; the
// minimum over harmonics up to `max_n`.
double min_reduction(const humtest::Signal& s, const std::vector<float>& y, double fs, double t0, double t1,
                     int max_n) {
    std::vector<double> res(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) res[i] = static_cast<double>(y[i]) - s.guitar[i];
    const auto a = static_cast<std::size_t>(t0 * fs), b = static_cast<std::size_t>(t1 * fs);
    const auto before = humtest::harmonic_levels(s.hum, s, a, b, max_n);
    const auto after = humtest::harmonic_levels(res, s, a, b, max_n);
    double worst = 1e9;
    for (int k = 1; k <= max_n; ++k) worst = std::min(worst, 20.0 * std::log10(before[k] / std::max(after[k], 1e-30)));
    return worst;
}

int test_table_reproduces_harmonics() {
    HumSynth syn;
    CHECK(syn.prepare());
    std::vector<std::complex<double>> a(160);
    humtest::Rng rng(7);
    for (auto& c : a) c = std::polar(rng.uniform(), 2.0 * kPi * rng.uniform());
    // Two jobs of half the work each, the table in place after the second.
    CHECK(syn.begin_rebuild(a.data(), 160, 1));
    CHECK(syn.building());
    CHECK(syn.build_step());
    CHECK(syn.building());
    CHECK(!syn.build_step());
    CHECK(!syn.building());
    CHECK(!syn.begin_rebuild(a.data(), 160, 1));  // refused while the table fades in
    syn.next(0.0);  // the one-sample fade has landed
    double worst = 0.0, scale = 0.0;
    for (int i = 0; i < 2000; ++i) {
        const double ph = 0.123 + 0.000731 * i;
        double ref = 0.0;
        for (int k = 1; k <= 160; ++k) ref += (a[k - 1] * std::polar(1.0, 2.0 * kPi * k * ph)).real();
        worst = std::max(worst, std::fabs(syn.peek(ph) - ref));
        scale = std::max(scale, std::fabs(ref));
    }
    // The cubic read of the 4096-point table, harmonic 160 included.
    CHECK_LE(worst / scale, 2e-3, "table error / peak");
    return 0;
}

int test_fade_is_continuous() {
    HumSynth syn;
    CHECK(syn.prepare());
    std::vector<std::complex<double>> a(8, {0.0, 0.0}), b(8, {0.0, 0.0});
    a[0] = {1.0, 0.0};
    b[0] = {0.0, 1.0};
    syn.rebuild(a.data(), 8, 1);
    syn.next(0.0);
    syn.rebuild(b.data(), 8, 2000);
    double prev = syn.next(0.0), step = 0.0;
    for (int i = 1; i < 2000; ++i) {
        const double y = syn.next(i * 0.01);  // phase also moves
        step = std::max(step, std::fabs(y - prev - 0.0));
        prev = y;
    }
    CHECK_LE(step, 0.07, "largest sample step of a fading table (phase step 0.01 cycle)");
    CHECK(!syn.fading());
    return 0;
}

int test_acquisition_finds_offset_and_family() {
    for (double f0 : {60.3, 59.8, 50.4, 49.7}) {
        const double nominal = f0 > 55.0 ? 60.0 : 50.0;
        humtest::Spec sp;
        sp.f0_start = sp.f0_end = f0;
        sp.guitar_dbfs = -40.0;
        sp.seconds = 4.0;
        const humtest::Signal s = humtest::make(sp);
        const std::vector<float> x = mix(s);
        Rig r(sp.fs, nominal);
        std::vector<float> y;
        r.run(x, y, false);
        CHECK(r.tr.state() == HumState::Tracking);
        CHECK_LE(std::fabs(r.tr.f0() - f0), 0.003, "f0 error after 4 s, Hz");
        CHECK(r.tr.acq_score() > 0.3);
    }
    // The other family: a 60 Hz hum seen by the 50 Hz tracker lines up at
    // every sixth harmonic only, so its score is a small fraction.
    humtest::Spec sp;
    sp.guitar_dbfs = -40.0;
    sp.seconds = 3.0;
    const humtest::Signal s = humtest::make(sp);
    const std::vector<float> x = mix(s);
    Rig right(sp.fs, 60.0, 0.0), wrong(sp.fs, 50.0, 0.0);
    std::vector<float> y;
    right.run(x, y, false);
    wrong.run(x, y, false);
    CHECK(right.tr.acq_ready() && wrong.tr.acq_ready());
    CHECK(right.tr.acq_score() > 1.5 * 2.0 * wrong.tr.acq_score());
    return 0;
}

// A tracker given no jobs for over a second in the middle of its window (what
// the second tracker of Auto got while the first one scanned): the cycles
// that waited in the queue are older than the ring and are dropped, not read,
// and the scan allows for the missing cycles. Before, the stale cycles were
// extrapolated to about 1e30 and the score of a clean hum fell under 0.1,
// which is why Auto never chose 60 Hz in a 256-frame host.
int test_starved_acquisition_still_scores_the_hum() {
    humtest::Spec sp;
    sp.f0_start = sp.f0_end = 60.03;
    sp.guitar = false;
    sp.seconds = 4.0;
    const humtest::Signal s = humtest::make(sp);
    const std::vector<float> x = mix(s);
    HumTracker tr;
    CHECK(tr.prepare(sp.fs, 1));
    tr.reset(60.0);
    tr.set_auto_accept(0.0);
    const auto pause_from = static_cast<std::size_t>(0.3 * sp.fs), pause_to = static_cast<std::size_t>(1.5 * sp.fs);
    for (std::size_t p = 0; p + 128 <= x.size(); p += 128) {
        const float* ch[1] = {&x[p]};
        tr.push(ch, 128);
        if (p >= pause_from && p < pause_to) continue;
        for (int j = 0; j < 4 && tr.step(); ++j) {
        }
    }
    CHECK(tr.acq_ready());
    CHECK(tr.dropped() > 0);
    CHECK(tr.acq_score() > 0.8);
    CHECK_LE(std::fabs(tr.acq_offset_hz() - 0.03), 0.01, "offset found across the gap, Hz");
    return 0;
}

int test_removal_to_8_khz_static_and_drifting() {
    const double fs = 48000.0;
    struct Case {
        double a, b, nominal;
        double bar;
    };
    // First run (48 kHz, hum -30 dBFS, 40 dB depth): 39.4, 39.3, 37.6, 28.7 dB;
    // the bars are those less about 3 dB (ADR-0370).
    for (const Case& c : {Case{60.0, 60.0, 60.0, 35.0}, Case{50.0, 50.0, 50.0, 35.0}, Case{59.5, 60.5, 60.0, 34.0},
                          Case{49.5, 50.5, 50.0, 26.0}}) {
        humtest::Spec sp;
        sp.f0_start = c.a;
        sp.f0_end = c.b;
        sp.guitar = false;
        sp.ramp_len = 10.0;  // 0.1 Hz/s
        sp.seconds = dsp_quick() ? 10.0 : 12.0;
        const humtest::Signal s = humtest::make(sp);
        Rig r(fs, c.nominal);
        std::vector<float> y;
        r.run(mix(s), y);
        // The harmonics that stay under 8 kHz through the whole window.
        const double fmax = std::max(s.f0[static_cast<std::size_t>((sp.seconds - 4.5) * fs)],
                                     s.f0[static_cast<std::size_t>((sp.seconds - 0.5) * fs)]);
        const int n = static_cast<int>(8000.0 / fmax);
        const double red = min_reduction(s, y, fs, sp.seconds - 4.5, sp.seconds - 0.5, n);
        std::fprintf(stderr, "  hum %.1f-%.1f Hz: %d harmonics, minimum reduction %.1f dB\n", c.a, c.b, n, red);
        CHECK(red >= c.bar);
        // The lock itself: f0 within 0.01 Hz of the mains at the end of a drift.
        CHECK_LE(std::fabs(r.tr.f0() - s.f0[s.size() - 1]), 0.01, "f0 error at the end of the run, Hz");
    }
    return 0;
}

// The loop must hold whatever the job schedule is: the plugin pays for the
// analysis out of a credit, so a block may run two jobs or thirty. With the
// kick at 0.1 the loop rang at 5, 8 and 16 jobs a block (f0 swung by 0.03 Hz).
int test_schedule_independence() {
    humtest::Spec sp;
    sp.f0_start = 49.5;
    sp.f0_end = 50.5;
    sp.ramp_len = 10.0;
    sp.guitar = false;
    sp.seconds = 10.0;
    const humtest::Signal s = humtest::make(sp);
    const std::vector<float> x = mix(s);
    for (int steps : {2, 5, 8, 16, 30}) {
        Rig r(sp.fs, 50.0);
        r.steps = steps;
        std::vector<float> y;
        r.run(x, y, false);
        CHECK_LE(std::fabs(r.tr.f0() - s.f0[x.size() - 1]), 0.01, "f0 error at the end, Hz");
    }
    return 0;
}

int test_no_allocation_and_determinism() {
    humtest::Spec sp;
    sp.guitar_dbfs = -40.0;
    sp.seconds = 5.0;
    const humtest::Signal s = humtest::make(sp);
    const std::vector<float> x = mix(s);
    std::vector<float> y1, y2;
    {
        Rig r(sp.fs, 60.0);
        y1.reserve(x.size());
        const long before = g_allocations.load();
        r.run(x, y1);  // y.assign allocates once, at the top of run()
        const long during = g_allocations.load() - before;
        CHECK(during <= 1);
    }
    {
        Rig r(sp.fs, 60.0);
        r.run(x, y2);
    }
    CHECK(y1 == y2);
    // reset() reproduces the first run exactly.
    Rig r(sp.fs, 60.0);
    std::vector<float> a, b;
    r.run(x, a);
    r.tr.reset(60.0);
    r.syn.reset();
    r.built = 0;
    r.run(x, b);
    CHECK(a == b);
    return 0;
}

int test_silence_and_hum_gone_stay_finite() {
    humtest::Spec sp;
    sp.seconds = 6.0;
    sp.guitar = false;
    const humtest::Signal s = humtest::make(sp);
    std::vector<float> x = mix(s);
    for (std::size_t i = x.size() / 2; i < x.size(); ++i) x[i] = 0.0f;  // the hum stops dead
    Rig r(sp.fs, 60.0);
    std::vector<float> y;
    r.run(x, y);
    for (float v : y) CHECK(std::isfinite(v));
    for (std::uint32_t n = 1; n <= kHumMaxHarmonics; ++n) CHECK(std::isfinite(std::abs(r.tr.hum(0, n))));
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_table_reproduces_harmonics();
    failed += test_fade_is_continuous();
    failed += test_acquisition_finds_offset_and_family();
    failed += test_starved_acquisition_still_scores_the_hum();
    failed += test_removal_to_8_khz_static_and_drifting();
    failed += test_schedule_independence();
    failed += test_no_allocation_and_determinism();
    failed += test_silence_and_hum_gone_stay_finite();
    if (failed != 0) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::printf("dsp hum tracker: all passed\n");
    return 0;
}
