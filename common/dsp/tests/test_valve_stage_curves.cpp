// SPDX-License-Identifier: GPL-3.0-or-later
//
// The pentode law and the ADAA curve (pentode.h, adaa.h; ADR-0357):
// the law against Koren's equation as published, the stage against its
// own load line, and ADAA's alias reduction against naive evaluation.
#include <cmath>
#include <cstdio>
#include <vector>

#include "check.h"
#include "sonora/dsp/adaa.h"
#include "sonora/dsp/pentode.h"
#include "valve_test_util.h"

namespace {

using sonora::dsp::PentodeDevice;
using sonora::dsp::PentodeStage;
using sonora::dsp::ValveCurve;

// Koren 1996, the pentode form, transcribed independently of pentode.cpp
// (plain log(1 + exp), no overflow guard: the grid below stays where it
// cannot overflow).
double koren_ip(const PentodeDevice& d, double vg1, double vg2, double vp) {
    const double e1 = (vg2 / d.kp) * std::log(1.0 + std::exp(d.kp * (1.0 / d.mu + vg1 / vg2)));
    const double sgn = e1 > 0.0 ? 1.0 : (e1 < 0.0 ? -1.0 : 0.0);
    return std::pow(e1, d.ex) / d.kg1 * (1.0 + sgn) * std::atan(vp / d.kvb);
}

int test_pentode_matches_published_equation() {
    const PentodeDevice d;
    double worst = 0.0;
    for (double vg1 = -30.0; vg1 <= 2.0; vg1 += 0.37) {
        for (double vg2 = 100.0; vg2 <= 300.0; vg2 += 50.0) {
            for (double vp = 1.0; vp <= 500.0; vp += 7.3) {
                const double ref = koren_ip(d, vg1, vg2, vp);
                const double got = sonora::dsp::pentode_currents(d, vg1, vg2, vp).ip;
                // Floor of 1 uA: near cutoff the reference's own log(1 + exp(z))
                // loses digits (measured 9.9e-10 relative at nA currents).
                const double err = std::fabs(got - ref) / (std::fabs(ref) + 1e-6);
                if (err > worst) worst = err;
            }
        }
    }
    std::printf("pentode law vs Koren 1996: worst relative error %.3g\n", worst);
    // The screen current, Koren's fixed 3/2 power whatever ex is.
    double worst_g2 = 0.0;
    for (double vg1 = -12.0; vg1 <= 0.0; vg1 += 0.5) {
        const double ref = std::pow(vg1 + 250.0 / d.mu, 1.5) / d.kg2;
        const double got = sonora::dsp::pentode_currents(d, vg1, 250.0, 250.0).ig2;
        worst_g2 = std::fmax(worst_g2, std::fabs(got - ref) / ref);
    }
    CHECK_LE(worst_g2, 1e-12, "screen current relative error");
    CHECK_LE(worst, 1e-9, "relative error");
    // No reverse conduction, no current without a screen.
    CHECK(sonora::dsp::pentode_currents(d, -5.0, 250.0, -10.0).ip == 0.0);
    CHECK(sonora::dsp::pentode_currents(d, -5.0, 0.0, 250.0).ip == 0.0);
    // Far past cutoff the softplus guard still returns a finite value.
    CHECK(std::isfinite(sonora::dsp::pentode_currents(d, 50.0, 250.0, 250.0).ip));
    return 0;
}

int test_pentode_derivative() {
    const PentodeDevice d;
    double worst = 0.0;
    for (double vp = 5.0; vp <= 400.0; vp += 11.0) {
        const double h = 1e-4;
        const double fd = (sonora::dsp::pentode_currents(d, -7.0, 250.0, vp + h).ip -
                           sonora::dsp::pentode_currents(d, -7.0, 250.0, vp - h).ip) / (2.0 * h);
        const double an = sonora::dsp::pentode_currents(d, -7.0, 250.0, vp).dip_dvpk;
        const double err = std::fabs(fd - an) / (std::fabs(an) + 1e-12);
        if (err > worst) worst = err;
    }
    CHECK_LE(worst, 1e-5, "dIp/dVpk relative error");
    return 0;
}

int test_pentode_stage_on_load_line() {
    PentodeStage st;
    CHECK(st.prepare());
    const auto& c = st.circuit();
    double worst = 0.0, prev = -1e9;
    bool monotone = true;
    for (double vin = -60.0; vin <= 30.0; vin += 0.05) {
        const double vp = st.plate_voltage(vin);
        const double ip = sonora::dsp::pentode_currents(st.device(), c.grid_bias_v + vin, c.screen_v, vp).ip;
        const double r = vp - c.supply_v + c.r_load * (ip - st.rest_plate_current());
        worst = std::fmax(worst, std::fabs(r));
        // Non-inverting view of the stage: rises with the grid.
        const double y = -st.tick(vin);
        monotone = monotone && y >= prev - 1e-9;
        prev = y;
    }
    std::printf("pentode stage: worst load-line residual %.3g V\n", worst);
    CHECK_LE(worst, 1e-6, "load-line residual (V)");
    CHECK(monotone);
    CHECK(std::fabs(st.tick(0.0)) < 1e-6);
    CHECK(std::isfinite(st.tick(std::nan(""))));
    return 0;
}

int test_curve_antiderivative() {
    ValveCurve c;
    CHECK(c.build([](double x) { return std::tanh(x); }, -8.0, 8.0, 4097));
    double worst_f = 0.0, worst_F = 0.0;
    for (double x = -10.0; x <= 10.0; x += 0.0137) {
        worst_f = std::fmax(worst_f, std::fabs(c.eval(x) - std::tanh(x)));
        // F(lo) = 0, so the exact reference is log cosh(x) - log cosh(lo).
        const double ref = std::log(std::cosh(x)) - std::log(std::cosh(-8.0));
        worst_F = std::fmax(worst_F, std::fabs(c.antiderivative(x) - ref));
    }
    std::printf("curve: |f - tanh| %.3g, |F - log cosh| %.3g\n", worst_f, worst_F);
    CHECK_LE(worst_f, 1e-5, "curve interpolation error");
    CHECK_LE(worst_F, 1e-4, "antiderivative error");
    // A held input returns the curve itself (the midpoint branch).
    c.reset(0.3);
    CHECK(std::fabs(c.process(0.3) - c.eval(0.3)) < 1e-12);
    CHECK(std::isfinite(c.process(std::nan(""))));
    CHECK(std::isfinite(c.process(INFINITY)));
    return 0;
}

// ADAA against naive evaluation of the same table, at 1x, on the plan's
// alias tone: 5 kHz, -6 dBFS, 48 kHz, through tanh(4x) (a hard curve,
// so the aliases are well above the measurement floor).
int test_adaa_reduces_aliasing() {
    ValveCurve c;
    CHECK(c.build([](double x) { return std::tanh(4.0 * x); }, -4.0, 4.0, 8193));
    const std::vector<float> x = valve_test::sine(5000.0, 0.5, 48000.0, 28800);
    std::vector<float> naive(x.size()), adaa(x.size());
    c.reset();
    for (std::size_t i = 0; i < x.size(); ++i) {
        naive[i] = static_cast<float>(c.eval(x[i]));
        adaa[i] = static_cast<float>(c.process(x[i]));
    }
    const double a_naive = valve_test::alias_dbc(naive);
    const double a_adaa = valve_test::alias_dbc(adaa);
    std::printf("tanh(4x), 5 kHz -6 dBFS @48k, 1x: naive %.1f dBc, ADAA %.1f dBc\n", a_naive, a_adaa);
    CHECK_LE(a_adaa - a_naive, -6.0, "ADAA improvement over naive (dB)");
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_pentode_matches_published_equation();
    failed += test_pentode_derivative();
    failed += test_pentode_stage_on_load_line();
    failed += test_curve_antiderivative();
    failed += test_adaa_reduces_aliasing();
    std::printf("%s (%d failed)\n", failed ? "FAIL" : "ok", failed);
    return failed ? 1 : 0;
}
