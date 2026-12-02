// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AS-2A side chain's amplifier stages: the triode pair's gain and its
// two clips, the pentode's operating point and gain, the long-tailed-pair
// wiring, and that the source node's choice acts as documented. Open loop:
// the side chain driven directly, each stage read through probe().
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "as2a_sidechain_rig.h"
#include "check.h"
#include "sonora/dsp/math.h"
// The tube sets are the library's private header: the test reads the set itself.
#include "../src/as2a_sidechain_tubes.h"

namespace {

using sonora::dsp::As2aPairWiring;
using sonora::dsp::As2aSideChain;
using sonora::dsp::As2aSideChainConfig;
using sonora::dsp::As2aSource;
using sonora::dsp::kTwoPi;
using namespace sonora::dsp::as2a_sc;

struct Peaks {
    double wiper = 0.0, tri_hi = -1e9, tri_lo = 1e9, pent_hi = -1e9, pent_lo = 1e9, grid_hi = -1e9;
};

// A sine of peak `amp` volts at node A, `cycles` cycles after a settling
// time; the extremes of each stage over the last ones.
Peaks drive(As2aSideChain& sc, double f, double amp, double seconds) {
    const double fs = sc.sample_rate();
    const long n = static_cast<long>(seconds * fs);
    Peaks p;
    for (long i = 0; i < n; ++i) {
        float a = static_cast<float>(amp * std::sin(kTwoPi * f * static_cast<double>(i) / fs));
        float o = 0.0f;
        sc.process(&a, &o, 1, nullptr, nullptr);
        if (i < n / 2) continue;
        const auto& pr = sc.probe();
        p.wiper = std::fmax(p.wiper, std::fabs(pr.wiper));
        p.tri_hi = std::fmax(p.tri_hi, pr.triode_plate);
        p.tri_lo = std::fmin(p.tri_lo, pr.triode_plate);
        p.pent_hi = std::fmax(p.pent_hi, pr.pentode_plate);
        p.pent_lo = std::fmin(p.pent_lo, pr.pentode_plate);
        p.grid_hi = std::fmax(p.grid_hi, pr.pentode_grid);
    }
    return p;
}

As2aSideChain make(const As2aSideChainConfig& cfg = {}) {
    As2aSideChain sc;
    sc.prepare(48000.0, 64, cfg);
    sc.set_peak_reduction(1.0f);
    sc.reset();
    return sc;
}

// The quiescent point of the 6AQ5 set on the schematic's network (10k plate
// load, screen from 220 V through 220k, 330R cathode), by calculation: plate
// 151.4 V, screen 58.1 V (220 V less 220k x 0.74 mA), cathode 2.51 V
// (Ik 7.6 mA). Bars are the calculated values with a few volts of slack.
int test_operating_point() {
    As2aSideChain sc = make();
    const auto p = sc.probe();  // a copy: the probe moves with every sample
    std::printf("  pentode at rest: plate %.1f V, screen %.1f V, cathode %.3f V\n", p.pentode_plate,
                p.screen, p.cathode);
    CHECK(std::fabs(p.pentode_plate - 151.4) < 3.0);
    CHECK(std::fabs(p.screen - 58.1) < 4.0);
    CHECK(std::fabs(p.cathode - 2.51) < 0.2);
    // Silence holds it there.
    float z[256] = {}, o[256];
    for (int i = 0; i < 200; ++i) sc.process(z, o, 256, nullptr, nullptr);
    CHECK(std::fabs(sc.probe().pentode_plate - p.pentode_plate) < 0.05);
    return 0;
}

// The pair's small-signal gain at 1 kHz: about 57 (35 dB) with the 1k
// cathode unbypassed, the same at 1 and 3 mV.
int test_triode_gain() {
    double g1 = 0.0, g3 = 0.0;
    for (double mv : {1.0, 3.0}) {
        As2aSideChain sc = make();
        const Peaks p = drive(sc, 1000.0, mv * 1e-3, 0.2);
        const double g = 0.5 * (p.tri_hi - p.tri_lo) / p.wiper;
        (mv == 1.0 ? g1 : g3) = g;
    }
    std::printf("  triode pair gain at 1 kHz: %.1f (1 mV), %.1f (3 mV)\n", g1, g3);
    CHECK(g3 > 50.0 && g3 < 62.0);
    CHECK(std::fabs(g1 / g3 - 1.0) < 0.03);
    return 0;
}

// The 6AQ5 set reproduces the published nominal point (calculated:
// 45.04 mA, 4.50 mA, 4.38 mS, 51.6 k). Plate current is core * atan(Vp/kvb).
int test_6aq5_nominal() {
    const PentodeSet& s = k6aq5;
    auto ip = [&](double vg, double vp) { return pentode_core(vg, 250.0, s) * std::atan(vp / s.kvb); };
    const double i0 = ip(-12.5, 250.0), h = 0.01;
    const double gm = (ip(-12.5 + h, 250.0) - ip(-12.5 - h, 250.0)) / (2 * h);
    const double rp = 2 * h / (ip(-12.5, 250.0 + h) - ip(-12.5, 250.0 - h));
    const double ig2 = pentode_screen_current(-12.5, 250.0, s);
    std::printf("  6AQ5: Ip %.2f mA, Ig2 %.2f mA, gm %.2f mS, rp %.1f k\n", i0 * 1e3, ig2 * 1e3,
                gm * 1e3, rp / 1e3);
    CHECK(std::fabs(i0 - 0.045) < 0.002);
    CHECK(std::fabs(ig2 - 0.0045) < 0.0003);
    CHECK(std::fabs(gm - 0.0045) < 0.0003);
    CHECK(std::fabs(rp - 52e3) < 2e3);
    return 0;
}

// The pentode's gain from its grid to its plate, read as the chain's
// plate swing over the grid's, in the linear range.
int test_pentode_gain() {
    As2aSideChain sc = make();
    // 0.2 mV in: 10 mV at the grid, well under the clamp and cutoff.
    const Peaks p = drive(sc, 1000.0, 0.2e-3, 0.3);
    const double gp = 0.5 * (p.pent_hi - p.pent_lo) / p.grid_hi;
    std::printf("  pentode gain %.1f (grid peak %.4f V)\n", gp, p.grid_hi);
    // Calculated small-signal gain on the 10k load at the rest point: 23.6
    // (gm about 3.6 mS there into rp || 10k); the old 60 to 120 was the stand-in's.
    CHECK(gp > 19.0 && gp < 28.0);
    return 0;
}

// Overdrive: the pair stays inside its curve's bounds (cutoff at the top,
// grid conduction at the bottom), the pentode between its supply and zero,
// and everything finite.
int test_clipping() {
    As2aSideChain sc = make();
    const Peaks p = drive(sc, 1000.0, 25.0, 0.2);
    std::printf("  pair at 25 V in: plate %.1f .. %.1f V; pentode plate %.1f .. %.1f V\n", p.tri_lo,
                p.tri_hi, p.pent_lo, p.pent_hi);
    CHECK(p.tri_hi <= 107.0 && p.tri_hi >= 100.0);
    CHECK(p.tri_lo >= -62.0 && p.tri_lo <= -50.0);
    CHECK(p.pent_hi <= 220.0 + 1e-9 && p.pent_lo >= 0.0);
    CHECK(p.grid_hi <= 0.3 + 1e-9);  // the grid's clamp
    CHECK(std::isfinite(sc.probe().el_volts));
    return 0;
}

// The alternate wiring is the owner's reading: same order of gain, a
// different curve, and no failure to build.
int test_long_tailed_wiring() {
    As2aSideChainConfig cfg;
    cfg.wiring = As2aPairWiring::LongTailed;
    As2aSideChain sc = make(cfg);
    const Peaks p = drive(sc, 1000.0, 2e-3, 0.2);
    const double g = 0.5 * (p.tri_hi - p.tri_lo) / p.wiper;
    std::printf("  long-tailed pair gain at 1 kHz: %.1f\n", g);
    CHECK(g > 45.0 && g < 68.0);
    const Peaks hot = drive(sc, 1000.0, 25.0, 0.2);
    // Section 1's plate swings from its cutoff (about +47 V) down to where it
    // draws the supply's whole share (about -116 V).
    CHECK(hot.tri_hi < 60.0 && hot.tri_hi > 30.0 && hot.tri_lo > -125.0 && hot.tri_lo < -80.0);
    return 0;
}

// NodeB with the Limit switch closed is node A (the 10k is bypassed): the
// same bits; open, the tap is lower, so the pair swings less.
int test_source_choice() {
    As2aSideChainConfig b;
    b.source = As2aSource::NodeB;
    As2aSideChain a = make(), nb = make(b);
    a.set_limit_closed(true);
    nb.set_limit_closed(true);
    float in[64], oa[64], ob[64];
    as2a_rig::Noise rng;
    for (int k = 0; k < 20; ++k) {
        for (float& v : in) v = static_cast<float>(0.01 * rng.next());
        a.process(in, oa, 64, nullptr, nullptr);
        nb.process(in, ob, 64, nullptr, nullptr);
        for (int i = 0; i < 64; ++i) CHECK(oa[i] == ob[i]);
    }
    nb.set_limit_closed(false);
    const Peaks open = drive(nb, 1000.0, 2e-3, 0.2);
    As2aSideChain a2 = make();
    const Peaks closed = drive(a2, 1000.0, 2e-3, 0.2);
    std::printf("  node B, limit open: wiper %.4f V against node A's %.4f V\n", open.wiper, closed.wiper);
    CHECK(open.wiper < closed.wiper * 0.9995);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_operating_point();
    failed += test_triode_gain();
    failed += test_pentode_gain();
    failed += test_6aq5_nominal();
    failed += test_clipping();
    failed += test_long_tailed_wiring();
    failed += test_source_choice();
    if (failed != 0) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::printf("dsp as2a_sidechain_amp: all passed\n");
    return 0;
}
