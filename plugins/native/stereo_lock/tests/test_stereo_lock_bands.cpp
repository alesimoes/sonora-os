// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Stereo Lock (ADR-0383), plan section 7, one band at a time: the soft
// dead band's shape, k <= 1 and a side never wider than it came in on
// random and adversarial material, correlation never lowered, no pumping on
// steady material, MAX on the applied gain, the attack and release times, and the six-band bank's
// sum flat at 44.1, 48 and 96 kHz.
#include <cmath>
#include <algorithm>
#include <functional>

#include "band_corrector.h"
#include "band_tracker.h"
#include "fixture.h"
#include "sonora/dsp/crossover.h"

namespace sl_test {

namespace {

using namespace sonora::native::stereo_lock;

constexpr double kFs = 48000.0;
constexpr std::uint32_t kBlock = 32;

// One band's chain as the processor runs it: control update, then the
// tracker and the corrector per sample. `each` sees every output sample.
struct Rig {
    BandTracker in;
    BandCorrector fix;
    BandSettings s;
    Ballistics b;
    explicit Rig(double window_ms, double attack_ms, double release_ms) {
        in.set_coefficient(BandTracker::coefficient(window_ms, kFs));
        const auto coef = [](double ms) { return 1.0 - std::exp(-static_cast<double>(kBlock) / (ms * 1e-3 * kFs)); };
        b = Ballistics{coef(attack_ms), coef(release_ms)};
    }
    // l, r: the band; calls block(i0) after each update and sample(i, l, r, l', r').
    void run(const std::vector<double>& l, const std::vector<double>& r, const std::function<void(std::size_t)>& block,
             const std::function<void(std::size_t, double, double, double, double)>& sample) {
        for (std::size_t pos = 0; pos < l.size(); pos += kBlock) {
            const auto m = static_cast<std::uint32_t>(std::min<std::size_t>(kBlock, l.size() - pos));
            fix.update(in, s, b, m);
            block(pos);
            for (std::uint32_t i = 0; i < m; ++i) {
                in.tick(l[pos + i], r[pos + i]);
                double dl = 0.0, dr = 0.0;
                if (!fix.idle()) fix.apply(i, l[pos + i], r[pos + i], dl, dr);
                sample(pos + i, l[pos + i], r[pos + i], l[pos + i] + dl, r[pos + i] + dr);
            }
        }
    }
};

void test_deadband_shape() {
    CHECK(soft_deadband(0.4, 0.5) == 0.0 && soft_deadband(-0.5, 0.5) == 0.0, "zero inside the dead band");
    CHECK(soft_deadband(1.0, 0.5) == 1.0 && soft_deadband(-4.0, 0.5) == -4.0, "the full imbalance above 2T");
    CHECK(soft_deadband(1.3, 0.0) == 1.3, "T = 0: no dead band");
    // Slope 0 at T, 1 above 2T, under 3 in the knee, and
    // no jump in it anywhere: the second difference stays tiny.
    double prev = 0.0, prev_step = 0.0, worst_step = 0.0, worst_bend = 0.0;
    for (int i = 1; i <= 3000; ++i) {
        const double d = i * 0.001;
        const double y = soft_deadband(d, 0.5);
        CHECK(y >= prev, "monotonic at %.3f", d);
        worst_step = std::fmax(worst_step, y - prev);
        if (i > 1) worst_bend = std::fmax(worst_bend, std::fabs((y - prev) - prev_step));
        prev_step = y - prev;
        prev = y;
    }
    CHECK(worst_step <= 0.0030, "slope at most 3 (%.5f per 1e-3 dB)", worst_step);
    CHECK(worst_bend <= 1e-4, "no kink: slope changes by %.2g per 1e-3 dB at most", worst_bend);
}

// One adversarial or random pair of band signals.
struct Material {
    const char* name;
    std::function<void(std::size_t, double, double, double&, double&)> make;
};

void test_never_wider() {
    const std::size_t n = static_cast<std::size_t>(3.0 * kFs);
    const std::vector<double> a = white(n, 71), c = white(n, 72), g = white(n / 12000 + 2, 73);
    const Material cases[] = {
        {"anti-phase, unbalanced", [](std::size_t, double x, double, double& l, double& r) { l = x; r = -0.5 * x; }},
        {"one-sided", [](std::size_t, double x, double, double& l, double& r) { l = x; r = 0.0; }},
        {"correlated, unbalanced", [](std::size_t, double x, double, double& l, double& r) { l = 0.3 * x; r = x; }},
        {"independent", [](std::size_t, double x, double y, double& l, double& r) { l = x; r = 0.6 * y; }},
        {"random changes", [&g](std::size_t i, double x, double y, double& l, double& r) {
             const double u = g[i / 12000], v = g[i / 12000 + 1];
             l = x * (1.0 + u);
             r = (v * x + (1.0 - std::fabs(v)) * y) * (1.0 - 0.5 * u);
         }},
    };
    for (const Material& mat : cases) {
        std::vector<double> l(n), r(n);
        for (std::size_t i = 0; i < n; ++i) mat.make(i, a[i], c[i], l[i], r[i]);
        Rig rig(50.0, 5.0, 50.0);
        rig.s = BandSettings{true, 6.0, 0.95, 1.0, 0.0};
        double k_max = 0.0;
        // Side and stereo powers per 0.1 s window, in and out.
        const std::size_t w = static_cast<std::size_t>(0.1 * kFs);
        double si = 0.0, so = 0.0, li = 0.0, ri = 0.0, lri = 0.0, lo = 0.0, ro = 0.0, lro = 0.0;
        double worst_side = 0.0, worst_corr = 0.0;
        rig.run(l, r, [&](std::size_t) { k_max = std::fmax(k_max, rig.fix.side_gain()); },
                [&](std::size_t i, double x, double y, double xo, double yo) {
                    si += 0.25 * (x - y) * (x - y);
                    so += 0.25 * (xo - yo) * (xo - yo);
                    li += x * x, ri += y * y, lri += x * y;
                    lo += xo * xo, ro += yo * yo, lro += xo * yo;
                    if ((i + 1) % w != 0) return;
                    if (i > static_cast<std::size_t>(0.5 * kFs) && si > 0.0) {
                        worst_side = std::fmax(worst_side, so / si);
                        if (li * ri > 0.0 && lo * ro > 0.0)
                            worst_corr = std::fmax(worst_corr, lri / std::sqrt(li * ri) - lro / std::sqrt(lo * ro));
                    }
                    si = so = li = ri = lri = lo = ro = lro = 0.0;
                });
        std::printf("  never wider, %s: k max %.4f, side out/in max %+.3f dB, correlation drop max %.4f\n", mat.name,
                    k_max, db(worst_side > 0.0 ? worst_side : 1e-12), worst_corr);
        CHECK(k_max <= 1.0, "%s: k <= 1", mat.name);
        CHECK(worst_side <= 1.02, "%s: side never wider (0.1 s windows)", mat.name);
        CHECK(worst_corr <= 0.01, "%s: correlation never lowered", mat.name);
    }
}

void test_no_pumping() {
    const std::size_t n = static_cast<std::size_t>(4.0 * kFs);
    const std::vector<double> m = white(n, 81), s = white(n, 82);
    std::vector<double> l(n), r(n);
    for (std::size_t i = 0; i < n; ++i) {
        l[i] = 0.3 * (m[i] + s[i]);
        r[i] = 0.3 * 1.41 * (m[i] - s[i]);  // +3 dB, correlation 0
    }
    Rig rig(200.0, 80.0, 800.0);
    rig.s = BandSettings{true, 6.0, 0.5, 0.6, 0.5};
    double gl_lo = 1e9, gl_hi = -1e9, k_lo = 1e9, k_hi = -1e9;
    rig.run(l, r,
            [&](std::size_t i) {
                if (i < static_cast<std::size_t>(2.0 * kFs)) return;
                const double gl = 20.0 * std::log10(rig.fix.gains().l), k = 20.0 * std::log10(rig.fix.side_gain());
                gl_lo = std::fmin(gl_lo, gl), gl_hi = std::fmax(gl_hi, gl);
                k_lo = std::fmin(k_lo, k), k_hi = std::fmax(k_hi, k);
            },
            [](std::size_t, double, double, double, double) {});
    std::printf("  no pumping: left gain %.3f..%.3f dB, side gain %.3f..%.3f dB\n", gl_lo, gl_hi, k_lo, k_hi);
    CHECK(gl_hi - gl_lo < 0.1, "balance gain ripple under 0.1 dB");
    CHECK(k_hi - k_lo < 0.1, "side gain ripple under 0.1 dB");
}

// MAX on the gains the band's corrector applies to each side (gains().l
// and .r, after the power renormalisation), not on a re-split of the output
// (that counts the neighbour band's skirt correction in). ADR-0383 step 2:
// c = soft_deadband(d) / 2 is clamped to +-MAX, then both sides are scaled
// so P_L' + P_R' = P_L + P_R. A side's applied gain is c plus that common
// renormalisation: bounded by 2 MAX (the renormalisation never exceeds the
// clamped split), and the L/R split is exactly 2c, so at most 2 MAX.
// R +5.8 dB over L, correlated: 2.9 dB a side is asked; MAX 1 caps it at
// 1 dB, MAX 6 lets it through.
void max_case(double max_db, double expect_db) {
    const std::size_t n = static_cast<std::size_t>(3.0 * kFs);
    const std::vector<double> m = white(n, 91);
    const double g = std::pow(10.0, 5.8 / 20.0);
    std::vector<double> l(n), r(n);
    for (std::size_t i = 0; i < n; ++i) l[i] = 0.3 * m[i], r[i] = 0.3 * g * m[i];
    Rig rig(200.0, 80.0, 800.0);
    rig.s = BandSettings{true, max_db, 0.5, 0.0, 0.5};
    double gl_hi = 0.0, gr_hi = 0.0, split_hi = 0.0;
    rig.run(l, r,
            [&](std::size_t) {
                const double gl = 20.0 * std::log10(rig.fix.gains().l), gr = 20.0 * std::log10(rig.fix.gains().r);
                gl_hi = std::fmax(gl_hi, std::fabs(gl));
                gr_hi = std::fmax(gr_hi, std::fabs(gr));
                split_hi = std::fmax(split_hi, std::fabs(gl - gr));
            },
            [](std::size_t, double, double, double, double) {});
    const double gl = 20.0 * std::log10(rig.fix.gains().l), gr = 20.0 * std::log10(rig.fix.gains().r);
    std::printf("  MAX %.0f dB: applied L %+.3f R %+.3f dB (peaks %.3f / %.3f), split peak %.3f dB\n", max_db, gl,
                gr, gl_hi, gr_hi, split_hi);
    CHECK(gl_hi <= 2.0 * max_db + 1e-9 && gr_hi <= 2.0 * max_db + 1e-9,
          "MAX %.0f: each side's applied gain within 2 MAX (L %.4f, R %.4f dB)", max_db, gl_hi, gr_hi);
    CHECK(split_hi <= 2.0 * max_db + 1e-9, "MAX %.0f: applied L/R split within 2 MAX (%.4f dB)", max_db, split_hi);
    // Left up, right down, and the split settles at 2 x the clamped c.
    CHECK(gl > 0.0 && gr < 0.0, "MAX %.0f: left raised, right lowered (L %+.3f, R %+.3f)", max_db, gl, gr);
    CHECK(std::fabs((gl - gr) - 2.0 * expect_db) <= 0.6, "MAX %.0f: applied split settles at %.2f dB (%.3f)",
          max_db, 2.0 * expect_db, gl - gr);
}

void test_max_bound() {
    max_case(1.0, 1.0);
    max_case(6.0, 2.9);
}

// The time from a step to 63 % of the correction's move.
void test_ballistics() {
    const double attack = 300.0, release = 1000.0;
    const std::size_t n = static_cast<std::size_t>(9.0 * kFs), on = static_cast<std::size_t>(1.0 * kFs),
                      off = static_cast<std::size_t>(5.0 * kFs);
    const std::vector<double> x = white(n, 91);
    std::vector<double> l(x), r(x);
    for (std::size_t i = on; i < off; ++i) r[i] *= 2.0;  // +6.02 dB
    Rig rig(50.0, attack, release);
    rig.s = BandSettings{true, 6.0, 0.5, 0.0, 0.0};
    std::vector<double> c(n / kBlock + 1);
    rig.run(l, r, [&](std::size_t i) { c[i / kBlock] = rig.fix.correction_db(); },
            [](std::size_t, double, double, double, double) {});
    const double top = c[off / kBlock - 1];
    double t_att = -1.0, t_rel = -1.0;
    for (std::size_t b = on / kBlock; b < off / kBlock && t_att < 0.0; ++b)
        if (std::fabs(c[b]) >= 0.632 * std::fabs(top)) t_att = static_cast<double>(b * kBlock - on) / kFs * 1e3;
    for (std::size_t b = off / kBlock; b < c.size() && t_rel < 0.0; ++b)
        if (std::fabs(c[b]) <= 0.368 * std::fabs(top)) t_rel = static_cast<double>(b * kBlock - off) / kFs * 1e3;
    std::printf("  ballistics: correction %.2f dB, attack %.0f ms (set %.0f), release %.0f ms (set %.0f)\n", top, t_att,
                attack, t_rel, release);
    CHECK(std::fabs(top - 3.01) < 0.1, "half the 6 dB imbalance each side, the left up: %.2f", top);
    CHECK(std::fabs(t_att - attack) <= 0.2 * attack, "attack within 20 %%");
    CHECK(std::fabs(t_rel - release) <= 0.2 * release, "release within 20 %%");
}

// |H(f)| of the bands' sum from its impulse response (0.5 s: the 150 Hz
// crossover's ringing is gone long before), so no window leaks.
void test_bank_sum_flat() {
    for (double fs : {44100.0, 48000.0, 96000.0}) {
        sonora::dsp::LrBank bank;
        bank.prepare(fs, 6, kDefaultXovers);
        const auto n = static_cast<std::size_t>(fs * 0.5);
        std::vector<double> h(n);
        double band[6];
        for (std::size_t i = 0; i < n; ++i) {
            bank.process(0, i == 0 ? 1.0 : 0.0, band);
            h[i] = band[0] + band[1] + band[2] + band[3] + band[4] + band[5];
        }
        double worst = 0.0;
        for (double f = 20.0; f < 0.45 * fs; f *= 1.19) {
            const double w = 2.0 * kPi * f / fs;
            double re = 0.0, im = 0.0;
            for (std::size_t i = 0; i < n; ++i) {
                re += h[i] * std::cos(w * static_cast<double>(i));
                im -= h[i] * std::sin(w * static_cast<double>(i));
            }
            worst = std::fmax(worst, std::fabs(10.0 * std::log10(re * re + im * im)));
        }
        std::printf("  six-band sum at %.0f Hz: worst %.5f dB\n", fs, worst);
        CHECK(worst <= 0.05, "the bank's sum is flat at %.0f Hz", fs);
    }
}

// Noise, then 10 s of silence, with flush() once per 32 samples as the
// plugin calls it and no flush-to-zero mode on this thread: the tail ends
// in exact zeros, never in subnormals.
void test_bank_flush() {
    sonora::dsp::LrBank bank;
    bank.prepare(kFs, 6, kDefaultXovers);
    const std::vector<double> x = white(static_cast<std::size_t>(0.5 * kFs), 101);
    const std::size_t n = x.size() + static_cast<std::size_t>(10.0 * kFs);
    double band[6];
    std::size_t subnormal = 0;
    bool zero_at_end = true;
    for (std::size_t i = 0; i < n; ++i) {
        if (i % kBlock == 0) bank.flush();
        bank.process(0, i < x.size() ? x[i] : 0.0, band);
        for (double v : band) {
            if (v != 0.0 && std::fpclassify(v) == FP_SUBNORMAL) ++subnormal;
            if (i + 1 == n && v != 0.0) zero_at_end = false;
        }
    }
    CHECK(subnormal == 0, "no subnormal band sample in 10 s of tail: %zu", subnormal);
    CHECK(zero_at_end && bank.finite(), "the tail ends in exact zeros");
}

}  // namespace

void band_tests() {
    test_bank_flush();
    test_deadband_shape();
    test_never_wider();
    test_no_pumping();
    test_max_bound();
    test_ballistics();
    test_bank_sum_flat();
}

}  // namespace sl_test
