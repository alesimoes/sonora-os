// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AS-2A audio path's distortion: THD against level (monotone, second
// harmonic first, as the concertina and the push-pull pair at their
// operating currents make it), a hot square that stays finite and inside
// the period, aliasing in eco and at 4x, and eco against standard (ADR-0356).
// Reference: the prototype of this model, 1 kHz, Limit closed, dark cell, THD
// of harmonics 2..6 at the secondary (0 dBFS here is -26 dBu at the primary):
//   -35 dBFS 0.02 %   -21 dBFS 0.11 %   -9 dBFS 0.46 %   +5 dBFS 3.6 %.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <vector>

#include "as2a_util.h"
#include "check.h"
#include "sonora/dsp/fft.h"

namespace {

using namespace as2a_test;
using sonora::dsp::As2aAudioPath;

constexpr int kPeriod = 48;
constexpr double kCps = 1.0 / kPeriod;

struct Harmonics {
    double h1 = 0.0, h2 = 0.0, h3 = 0.0, thd_percent = 0.0;
};

Harmonics measure(As2aAudioPath& p, double level_dbfs) {
    const int settle = 40 * kPeriod, n = 40 * kPeriod;
    const Run r = run_tone(p, kCps, level_dbfs, settle + n);
    Harmonics h;
    double rest = 0.0;
    for (int k = 1; k <= 6; ++k) {
        const double a = component(r.out, settle, n, kCps * k);
        if (k == 1) h.h1 = a;
        if (k == 2) h.h2 = a;
        if (k == 3) h.h3 = a;
        if (k >= 2) rest += a * a;
    }
    h.thd_percent = 100.0 * std::sqrt(rest) / h.h1;
    return h;
}

int test_thd_against_level() {
    As2aAudioPath p;
    CHECK(p.prepare(48000.0, 4, 512));
    const double levels[] = {-35.0, -21.0, -9.0, 0.0, 5.0};
    double prev = 0.0;
    double thd[5];
    for (int i = 0; i < 5; ++i) {
        const Harmonics h = measure(p, levels[i]);
        thd[i] = h.thd_percent;
        std::printf("THD %+.0f dBFS: %.4f %% (H2 %.4f %%, H3 %.4f %%)\n", levels[i], h.thd_percent,
                    100.0 * h.h2 / h.h1, 100.0 * h.h3 / h.h1);
        CHECK(h.thd_percent > prev);  // monotone rise with level
        prev = h.thd_percent;
        if (levels[i] <= 0.0) CHECK(h.h2 > 3.0 * h.h3);  // even order first below clipping
    }
    // Generous bars around the prototype's figures: the tube sets are stand-ins.
    CHECK(thd[1] > 0.04 && thd[1] < 0.4);
    CHECK(thd[2] > 0.15 && thd[2] < 1.2);
    CHECK(thd[4] > 1.5 && thd[4] < 12.0);
    return 0;
}

int test_eco_thd_within_1_db_of_standard() {
    As2aAudioPath eco, std4;
    CHECK(eco.prepare(48000.0, 1, 512));
    CHECK(std4.prepare(48000.0, 4, 512));
    for (double level : {-21.0, -9.0, 0.0}) {
        const double a = measure(eco, level).thd_percent;
        const double b = measure(std4, level).thd_percent;
        std::printf("THD %+.0f dBFS: eco %.4f %%, 4x %.4f %% (%+.2f dB)\n", level, a, b, db(a / b));
        CHECK(std::fabs(db(a / b)) < 1.0);
    }
    return 0;
}

int test_hot_square_is_finite_and_bounded() {
    for (unsigned f : {1u, 4u}) {
        As2aAudioPath p;
        CHECK(p.prepare(48000.0, f, 512));
        const int n = 48000;
        std::vector<float> x(static_cast<std::size_t>(n)), y(static_cast<std::size_t>(n));
        // +12 dB above 0 dBFS, 100 Hz and 3 kHz squares, the cell dark and at 5k.
        for (double cell : {0.0, 5e3}) {
            for (int period : {480, 16}) {
                for (int i = 0; i < n; ++i)
                    x[static_cast<std::size_t>(i)] = ((i / (period / 2)) % 2 == 0) ? 4.0f : -4.0f;
                std::vector<float> sh;
                if (cell > 0.0) sh.assign(static_cast<std::size_t>(n), static_cast<float>(cell));
                p.reset();
                p.process(x.data(), y.data(), n, sh.empty() ? nullptr : sh.data(), nullptr);
                float peak = 0.0f;
                for (float v : y) {
                    CHECK(std::isfinite(v));
                    peak = std::max(peak, std::fabs(v));
                }
                // The output stage clips near 70 V on the secondary: 16 units at 0 dBFS = 4.36 V.
                std::printf("hot square %ux period %d cell %.0f: peak %.2f units, restarts %llu\n", f, period, cell,
                            peak, static_cast<unsigned long long>(p.restarts()));
                CHECK(peak < 30.0f);
            }
        }
    }
    return 0;
}

// Largest bin that is neither the fundamental, an in-band harmonic nor near DC,
// in dB below the fundamental; coherent tone, rectangular window.
double spur_dbc(const std::vector<float>& y, int bin, int fft_n) {
    sonora::dsp::RealFft fft;
    if (!fft.prepare(static_cast<std::uint32_t>(fft_n))) return 0.0;
    std::vector<double> x(static_cast<std::size_t>(fft_n));
    for (int i = 0; i < fft_n; ++i) x[static_cast<std::size_t>(i)] = y[y.size() - static_cast<std::size_t>(fft_n) + static_cast<std::size_t>(i)];
    std::vector<std::complex<double>> spec(static_cast<std::size_t>(fft_n / 2 + 1));
    fft.forward(x.data(), spec.data());
    std::vector<bool> skip(spec.size(), false);
    for (int k = 0; k < 16; ++k) skip[static_cast<std::size_t>(k)] = true;
    for (int h = 1; h * bin <= fft_n / 2; ++h)
        for (int d = -1; d <= 1; ++d) {
            const int b = h * bin + d;
            if (b >= 0 && b < static_cast<int>(skip.size())) skip[static_cast<std::size_t>(b)] = true;
        }
    double top = 0.0;
    for (std::size_t b = 0; b < spec.size(); ++b)
        if (!skip[b]) top = std::max(top, std::abs(spec[b]));
    return db(top / std::abs(spec[static_cast<std::size_t>(bin)]));
}

int test_aliasing() {
    const int fft_n = 16384, bin = 3137;  // 9.19 kHz at 48 kHz: the 3rd harmonic folds to 20.4 kHz
    const double cps = static_cast<double>(bin) / fft_n;
    const double bars[] = {-80.0, -90.0};
    const unsigned factors[] = {1u, 4u};
    for (int c = 0; c < 2; ++c) {
        As2aAudioPath p;
        CHECK(p.prepare(48000.0, factors[c], 512));
        const Run r = run_tone(p, cps, -18.0, fft_n + 16384);
        const double s = spur_dbc(r.out, bin, fft_n);
        std::printf("aliasing %ux: strongest non-harmonic bin %.1f dBc (bar %.0f)\n", factors[c], s, bars[c]);
        CHECK(s < bars[c]);
    }
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_thd_against_level();
    failed += test_eco_thd_within_1_db_of_standard();
    failed += test_hot_square_is_finite_and_bounded();
    failed += test_aliasing();
    if (failed != 0) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::printf("dsp as2a distortion: all passed\n");
    return 0;
}
