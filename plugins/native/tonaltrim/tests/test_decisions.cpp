// SPDX-License-Identifier: GPL-3.0-or-later
//
// Plan §7 tests 2, 3, 7 (stability) and 10: what the decider does with a
// burst, a slow tilt, a steady colour, and a fuzz of the hard clamp.
#include <cmath>
#include <cstdio>
#include <vector>

#include "check.h"
#include "signals.h"

using namespace sonora::tonaltrim;
using namespace tt_test;

namespace {

const char* name(Quality q) { return q == Quality::High ? "High" : "Live"; }

// Pink with a band-limited copy of itself added between t0 and t1 seconds,
// the copy's gain from boost_db(t) (the band's level rise).
Stereo pink_with_band(double rate, double seconds, double fc, double t0, double t1,
                      const std::function<double(double)>& boost_db) {
    const std::size_t n = static_cast<std::size_t>(seconds * rate);
    Stereo s(n);
    Pink pink(21);
    BandPass bp(fc, 2.0, rate);
    for (std::size_t i = 0; i < n; ++i) {
        const double t = i / rate;
        const double p = pink.next();
        const double band = bp.next(p);
        // In phase with the band's own content: (1 + a) on its amplitude.
        const double a = (t >= t0 && t < t1) ? std::pow(10.0, boost_db(t) / 20.0) - 1.0 : 0.0;
        s.l[i] = s.r[i] = static_cast<float>(p + a * band);
    }
    return s;
}

// The mean band power of band b over a signal, as the analyzer reads it.
double band_power(const Stereo& s, Quality q, std::uint32_t b) {
    Geometry g;
    make_geometry(48000.0, q, g);
    Analyzer a;
    a.prepare(g.rate, g.analysis_n);
    double acc = 0.0, p[kBands];
    int frames = 0;
    for (std::size_t at = 0; at + g.analysis_n <= s.l.size(); at += g.hop, ++frames) {
        std::vector<double> x(s.l.begin() + at, s.l.begin() + at + g.analysis_n);
        a.band_powers(x.data(), p);
        acc += p[b];
    }
    return acc / frames;
}

// 2. +8 dB for 30 ms in the 2 kHz band (a tone at the band's centre, so the
// neighbours' triangles, zero there, see none of it; 1 ms raised-cosine
// edges), peaks corrector only, full depth: the band reaches -3 dB and
// never below, the neighbours stay under 1 dB, and it is back near 0
// within 300 ms.
int burst_gets_exactly_three(Quality q) {
    const double rate = 48000.0;
    TonalTrimCore core;
    CHECK(core.prepare(rate, 2, q));
    Params p;
    p.depth = 1.0;
    p.tonal_weight = 0.0;
    core.set_params(p);
    const double t0 = 3.0, t1 = 3.03;
    const std::uint32_t band = band_near(2000.0);
    const double fc = band_centres()[band];
    Stereo in = pink_with_band(rate, 4.0, fc, 0.0, 0.0, [](double) { return 0.0; });
    const double amp = std::sqrt(2.0 * band_power(in, q, band) * (std::pow(10.0, 0.8) - 1.0));
    for (std::size_t i = static_cast<std::size_t>(t0 * rate); i < static_cast<std::size_t>(t1 * rate); ++i) {
        const double t = i / rate;
        const double edge = std::min({1.0, (t - t0) / 0.001, (t1 - t) / 0.001});
        const double env = 0.5 - 0.5 * std::cos(kPi * std::max(0.0, edge));
        in.l[i] = in.r[i] = static_cast<float>(in.l[i] + amp * env * std::sin(2 * kPi * fc * t));
    }
    double lowest = 0.0, neighbour = 0.0, after = 0.0;
    // The decision for audio at t is made when the window holds it: the
    // hop FIFO and the analysis see it at once; the 300 ms count from the
    // burst's end in the analysis frame.
    const double back_at = t1 + 0.300 + static_cast<double>(core.geometry().analysis_n) / rate;
    Stereo out;
    run(core, in, out, fixed(core.geometry().hop), [&](std::size_t done) {
        const auto& g = core.gains(0);
        lowest = std::min(lowest, g[band]);
        neighbour = std::max({neighbour, std::fabs(g[band - 1]), std::fabs(g[band + 1])});
        if (done / rate >= back_at) after = std::max(after, std::fabs(g[band]));
    });
    std::printf("burst %s: band %u min g = %.4f dB (bar -3.0 +-0.1, never below), "
                "neighbours max |g| = %.3f (bar < 1), |g| 300 ms after = %.4f (bar < 0.1)\n",
                name(q), band, lowest, neighbour, after);
    CHECK(lowest >= -kMaxRangeDb);
    CHECK_LE(lowest, -2.9, "burst band min gain dB");
    CHECK_LE(neighbour, 1.0 - 1e-9, "neighbour |g| dB");
    CHECK_LE(after, 0.1, "gain 300 ms after the burst, dB");
    return 0;
}

// 3. A band tilting from 0 to +6 dB over 20 s, tonal corrector only: the
// gain follows down and stops at the clamp.
int ramp_follows_then_clamps() {
    const double rate = 48000.0;
    TonalTrimCore core;
    CHECK(core.prepare(rate, 2, Quality::Live));
    Params p;
    p.depth = 1.0;
    p.tonal_weight = 1.0;
    core.set_params(p);
    const Stereo in = pink_with_band(rate, 24.0, 4000.0, 0.0, 99.0,
                                     [](double t) { return std::min(t, 20.0) * 6.0 / 20.0; });
    const std::uint32_t band = band_near(4000.0);
    double lowest = 0.0, at_5s = 0.0, at_end = 0.0;
    Stereo out;
    run(core, in, out, fixed(128), [&](std::size_t done) {
        const double g = core.gains(0)[band];
        lowest = std::min(lowest, g);
        if (done == static_cast<std::size_t>(5.0 * rate)) at_5s = g;
        at_end = g;
    });
    std::printf("ramp: g(5 s) = %.3f, g(24 s) = %.4f, min = %.4f dB\n", at_5s, at_end, lowest);
    CHECK(lowest >= -kMaxRangeDb);
    CHECK(at_5s < 0.0 && at_5s > at_end);
    CHECK_LE(at_end, -2.9, "ramp final gain dB");
    return 0;
}

// One drum-like click: a fixed pink-noise realisation (the programme's own
// shape) under a 5 ms exponential decay, peak about 0.9.
std::vector<double> make_click(double rate) {
    std::vector<double> c(static_cast<std::size_t>(0.04 * rate));
    Pink pink(42);
    for (std::size_t i = 0; i < c.size(); ++i) c[i] = 16.0 * std::exp(-i / (0.005 * rate)) * pink.next();
    return c;
}

// Renders clicks every 0.5 s from 1 s on, over a pink bed of `bed` level,
// default settings, Live; returns the output and calls on_hop after each.
Stereo render_clicks(TonalTrimCore& core, double bed, const std::function<void(std::size_t)>& on_hop) {
    const double rate = 48000.0;
    core.prepare(rate, 2, Quality::Live);
    const std::size_t n = static_cast<std::size_t>(8.0 * rate);
    const std::vector<double> click = make_click(rate);
    Stereo in(n);
    Pink pink(41);
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t ph = i % 24000;
        const double c = (i >= 48000 && ph < click.size()) ? click[ph] : 0.0;
        in.l[i] = in.r[i] = static_cast<float>(bed * pink.next() + c);
    }
    Stereo out;
    run(core, in, out, fixed(128), on_hop);
    return out;
}

// 4. Clicks with the programme's own shape over a pink bed, default
// settings: once settled (4 s), no click moves any gain by more than 1 dB
// from where it stood just before the click (no pumping).
int clicks_do_not_pump() {
    TonalTrimCore core;
    std::array<double, kBands> before{};
    double moved = 0.0;
    render_clicks(core, 0.05, [&](std::size_t done) {
        const std::size_t ph = done % 24000;
        if (done < 4 * 48000) return;
        if (ph == 0) before = core.gains(0);  // the hop just before a click
        for (std::uint32_t b = 0; b < kBands; ++b) moved = std::max(moved, std::fabs(core.gains(0)[b] - before[b]));
    });
    std::printf("clicks on pink: max gain move per click = %.3f dB (bar < 1)\n", moved);
    CHECK_LE(moved, 1.0 - 1e-9, "gain move on clicks dB");
    return 0;
}

// 4. Pre-ring in Live (no look-ahead): clicks alone, default settings; the
// output in the taps / 2 samples before each click comes out (its
// pre-ring, if the curve under it moved) stays under -60 dB re the click
// peak.
int click_pre_ring_live() {
    TonalTrimCore core;
    const Stereo out = render_clicks(core, 0.0, {});
    const std::size_t lat = core.latency(), half = core.geometry().fir_taps / 2;
    const std::vector<double> click = make_click(48000.0);
    double peak = 0.0;
    for (double v : click) peak = std::max(peak, std::fabs(v));
    double pre = 0.0;
    for (std::size_t c = 48000; c + lat < out.l.size(); c += 24000)
        for (std::size_t i = c + lat - half; i < c + lat; ++i) pre = std::max(pre, std::fabs(double(out.l[i])));
    const double pre_db = db(pre / peak);
    std::printf("clicks alone, Live: pre-ring %.1f dB re click peak (bar < -60; -6000 = exact 0)\n", pre_db);
    CHECK_LE(pre_db, -60.0, "pre-ring dB");
    return 0;
}

// 7. A steady colour (+4 dB at 4 kHz on pink), full depth: no band flips
// between boost and cut more than twice a second.
int steady_input_does_not_chatter() {
    const double rate = 48000.0;
    TonalTrimCore core;
    CHECK(core.prepare(rate, 2, Quality::Live));
    Params p;
    p.depth = 1.0;
    core.set_params(p);
    const double seconds = 20.0;
    const Stereo in = pink_with_band(rate, seconds, 4000.0, 0.0, 99.0, [](double) { return 4.0; });
    int sign[kBands] = {};
    int flips[kBands] = {};
    Stereo out;
    run(core, in, out, fixed(128), [&](std::size_t) {
        for (std::uint32_t b = 0; b < kBands; ++b) {
            const double g = core.gains(0)[b];
            const int s = g > 0.05 ? 1 : (g < -0.05 ? -1 : 0);
            if (s != 0 && sign[b] != 0 && s != sign[b]) ++flips[b];
            if (s != 0) sign[b] = s;
        }
    });
    int worst = 0;
    for (int f : flips) worst = std::max(worst, f);
    std::printf("stability: most boost/cut flips in a band = %d in %.0f s (bar < %.0f)\n", worst, seconds,
                2.0 * seconds);
    CHECK_LE(worst, 2.0 * seconds - 1.0, "sign flips per band");
    return 0;
}

// 10. Fuzz: random signals x random (and hostile) settings; at every hop,
// every gain within the effective range, the side within 1.5 dB.
int clamp_fuzz() {
    Rng rng(77);
    const int cases = 200;
    double worst_excess = -1e9;
    for (int k = 0; k < cases; ++k) {
        const double rate = rng.uniform() < 0.5 ? 48000.0 : 44100.0;
        const Quality q = rng.uniform() < 0.5 ? Quality::Live : Quality::High;
        TonalTrimCore core;
        CHECK(core.prepare(rate, 2, q));
        Params p;
        p.depth = rng.uniform() * 1.2;
        p.range_db = rng.uniform() < 0.1 ? std::nan("") : 0.2 + rng.uniform() * 4.0;
        p.speed = 0.25 + rng.uniform() * 5.0;
        p.tonal_weight = rng.uniform();
        p.mid_side = rng.uniform() < 0.4;
        for (double& t : p.target_db) t = (rng.uniform() - 0.5) * 30.0;
        if (rng.uniform() < 0.1) p.target_db[3] = INFINITY;
        core.set_params(p);
        const Params s = sanitize(p);
        const std::size_t n = static_cast<std::size_t>(0.4 * rate);
        Stereo in(n);
        Pink pink(1000 + k);
        Rng w(5000 + k);
        const double mix = rng.uniform(), level = std::pow(10.0, -rng.uniform() * 3.0);
        const double f = 40.0 * std::pow(400.0, rng.uniform());
        for (std::size_t i = 0; i < n; ++i) {
            const double burst = (i / 2400) % 3 == 0 ? std::sin(2 * kPi * f * i / rate) : 0.0;
            const double x = level * (mix * pink.next() + (1 - mix) * w.white() * 0.3 + 0.5 * burst);
            in.l[i] = static_cast<float>(x);
            in.r[i] = static_cast<float>(x * (1.0 - mix) + w.white() * 0.05);
        }
        Stereo out;
        bool ok = true;
        run(core, in, out, fixed(97), [&](std::size_t) {
            for (std::uint32_t b = 0; b < kBands; ++b) {
                worst_excess = std::max(worst_excess, std::fabs(core.gains(0)[b]) - s.range_db);
                ok = ok && std::fabs(core.gains(0)[b]) <= s.range_db;
                if (core.mid_side()) {
                    const double side_cap = std::min(s.range_db, kSideMaxRangeDb);
                    worst_excess = std::max(worst_excess, std::fabs(core.gains(1)[b]) - side_cap);
                    ok = ok && std::fabs(core.gains(1)[b]) <= side_cap;
                }
            }
        });
        for (std::size_t i = 0; i < n; ++i) ok = ok && std::isfinite(out.l[i]) && std::isfinite(out.r[i]);
        if (!ok) {
            std::fprintf(stderr, "fuzz case %d out of range or non-finite\n", k);
            return 1;
        }
    }
    std::printf("clamp fuzz: %d cases, max(|g| - range) = %.3g dB (bar <= 0)\n", cases, worst_excess);
    return 0;
}

}  // namespace

int main() {
    int failures = 0;
    failures += burst_gets_exactly_three(Quality::Live);
    failures += burst_gets_exactly_three(Quality::High);
    failures += ramp_follows_then_clamps();
    failures += clicks_do_not_pump();
    failures += click_pre_ring_live();
    failures += steady_input_does_not_chatter();
    failures += clamp_fuzz();
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
