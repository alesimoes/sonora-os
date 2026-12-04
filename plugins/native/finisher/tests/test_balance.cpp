// SPDX-License-Identifier: GPL-3.0-or-later
//
// Does the Finisher balance? Measured at its OUTPUT, not on its decided
// gains: a programme with a known tonal error against a known target goes
// through the core, and the long-term band shape of what comes out is read
// with an analysis far finer than the core's own (16384 points, 2.9 Hz
// bins), so the measurement does not share the processor's blind spots.
//
//   1. a bass deficit at 120 Hz is lifted there, without pushing the band
//      above it past the target (the bug: Tonal Trim's 256-tap FIR, 750 Hz
//      of main lobe, realised a fraction of a bass correction and smeared
//      it upwards: here 1.4 dB of lift, 2.4 dB with the Master's 1024);
//   2. the residual RMS error against the target, over the profile's
//      bands, is cut by two thirds at Amount 100 % (62 % with 256 taps,
//      70 % with 1024);
//   3. at the default Amount (60 %) by at least 40 %: the decider corrects
//      Amount x the profile's tonal weight (0.8) of a steady error.
// All synthetic and seeded.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "check.h"
#include "fin_signals.h"
#include "sonora/tonaltrim/analyzer.h"

using namespace fin_test;

namespace {

namespace tt = sonora::tonaltrim;
using Shape = fin::BandArray;

double seconds() { return quick() ? 12.0 : 24.0; }

// dB re pink per band of mean(L^2, R^2), Hann frames half overlapped, from
// sample `from` on.
Shape long_term_shape(const Stereo& x, std::size_t from) {
    constexpr std::uint32_t kN = 16384;
    tt::Analyzer a;
    Shape acc{};
    if (!a.prepare(kFs, kN)) return acc;
    std::vector<double> frame(kN);
    double p[fin::kBands];
    for (std::size_t s = from; s + kN <= x.l.size(); s += kN / 2) {
        for (const std::vector<float>* ch : {&x.l, &x.r}) {
            for (std::uint32_t i = 0; i < kN; ++i) frame[i] = (*ch)[s + i];
            a.band_powers(frame.data(), p);
            for (std::uint32_t b = 0; b < fin::kBands; ++b) acc[b] += p[b];
        }
    }
    for (std::uint32_t b = 0; b < fin::kBands; ++b)
        acc[b] = 10.0 * std::log10(acc[b] / a.bands().pink_ref[b] + 1e-30);
    return acc;
}

// Shape minus target, both mean-removed over the bands inside [lo, hi]
// (the decider's own definition: shape, not level). Bands outside read 0.
Shape error_vs(const Shape& m, const fin::ProfileRt& p) {
    const Shape c = tt::band_centres();
    double sm = 0.0, st = 0.0;
    int n = 0;
    for (std::uint32_t b = 0; b < fin::kBands; ++b)
        if (c[b] >= p.low_hz && c[b] <= p.high_hz) {
            sm += m[b];
            st += p.target_db[b];
            ++n;
        }
    Shape e{};
    for (std::uint32_t b = 0; b < fin::kBands; ++b)
        if (c[b] >= p.low_hz && c[b] <= p.high_hz) e[b] = (m[b] - sm / n) - (p.target_db[b] - st / n);
    return e;
}

double rms(const Shape& e) {
    double s = 0.0;
    int n = 0;
    for (double v : e)
        if (v != 0.0) {
            s += v * v;
            ++n;
        }
    return n > 0 ? std::sqrt(s / n) : 0.0;
}

// Pink with a deficit at 120 Hz and an excess at 10 kHz: what a
// thin, harsh mix looks like against a pink target.
Stereo thin_harsh_mix() {
    Stereo x = pink_ms(seconds(), -10.0, 1.0, 7);
    shape_band(x, 120.0, 2.0, -0.6);
    shape_band(x, 10000.0, 1.0, 1.0);
    return x;
}

struct Result {
    Shape before{}, after{};
};

Result run_through(const Stereo& x, double depth) {
    fin::FinisherCore core;
    Result r;
    if (!core.prepare(kFs, 2, fin::Quality::Live, fin::Variant::Master)) return r;
    fin::Params p = quiet_params();
    p.depth = depth;
    p.range_db = fin::kMaxRangeDb;
    p.profile.low_hz = 40.0;
    core.set_params(p);
    Stereo y;
    run(core, x, y);
    // Settled: the tonal corrector's memory is 3 s.
    const std::size_t from = x.l.size() / 3;
    r.before = error_vs(long_term_shape(x, from), p.profile);
    r.after = error_vs(long_term_shape(y, from + core.latency()), p.profile);
    return r;
}

std::uint32_t band_at(double hz) {
    const Shape c = tt::band_centres();
    std::uint32_t best = 0;
    for (std::uint32_t b = 1; b < fin::kBands; ++b)
        if (std::fabs(std::log(c[b] / hz)) < std::fabs(std::log(c[best] / hz))) best = b;
    return best;
}

int test_bass_is_lifted_where_it_is_missing() {
    const Result r = run_through(thin_harsh_mix(), 1.0);
    const std::uint32_t b120 = band_at(120.0), b200 = band_at(215.0);
    const double lifted = r.after[b120] - r.before[b120];
    std::printf("120 Hz deficit: error %.2f -> %.2f dB (lifted %.2f); 215 Hz error %.2f -> %.2f dB\n",
                r.before[b120], r.after[b120], lifted, r.before[b200], r.after[b200]);
    if (std::getenv("FIN_DEBUG"))
        for (std::uint32_t b = 0; b < fin::kBands; ++b)
            std::printf("  %6.0f Hz %6.2f -> %6.2f\n", tt::band_centres()[b], r.before[b], r.after[b]);
        CHECK(lifted > 2.0);
    CHECK_LE(std::fabs(r.after[b200]), std::fabs(r.before[b200]) + 0.5, "215 Hz band: |error| after");
    return 0;
}

int test_residual_is_cut() {
    const Stereo x = thin_harsh_mix();
    for (double depth : {1.0, 0.6}) {
        const Result r = run_through(x, depth);
        const double e0 = rms(r.before), e1 = rms(r.after);
        const double cut = 1.0 - e1 / e0;
        std::printf("Amount %.0f %%: residual %.2f -> %.2f dB RMS, cut %.0f %%\n", depth * 100.0, e0, e1, cut * 100.0);
        CHECK(cut > (depth == 1.0 ? 0.66 : 0.40));
    }
    return 0;
}

}  // namespace

int main() {
    int r = 0;
    r = r != 0 ? r : test_bass_is_lifted_where_it_is_missing();
    r = r != 0 ? r : test_residual_is_cut();
    if (r == 0) std::printf("test_native_finisher_balance: pass\n");
    return r;
}
