// SPDX-License-Identifier: GPL-3.0-or-later
//
// Plan §7 tests 1 and 8: pink noise stays neutral, and with the gains at
// 0 the plugin is a pure delay (null, ripple), plus the realised curve of
// the FIR never exceeding the band gains it was built from.
#include <cmath>
#include <cstdio>

#include "check.h"
#include "signals.h"

using namespace sonora::tonaltrim;
using namespace tt_test;

namespace {

const char* name(Quality q) { return q == Quality::High ? "High" : "Live"; }

// 1. Pink, Neutral target, default settings: |g_b| < 0.3 dB after 3 s.
int pink_stays_neutral(Quality q) {
    const double rate = 48000.0;
    TonalTrimCore core;
    CHECK(core.prepare(rate, 2, q));
    const std::size_t n = static_cast<std::size_t>(30.0 * rate);
    Stereo in(n);
    Pink pl(11), pr(12);
    for (std::size_t i = 0; i < n; ++i) {
        in.l[i] = static_cast<float>(pl.next());
        in.r[i] = static_cast<float>(pr.next());
    }
    Stereo out;
    double worst[kBands] = {};
    const std::size_t settle = static_cast<std::size_t>(3.0 * rate);
    run(core, in, out, fixed(core.geometry().hop), [&](std::size_t done) {
        if (done < settle) return;
        for (std::uint32_t b = 0; b < kBands; ++b)
            worst[b] = std::max(worst[b], std::fabs(core.gains(0)[b]));
    });
    double all = 0.0;
    for (std::uint32_t b = 0; b < kBands; ++b) all = std::max(all, worst[b]);
    std::printf("pink %s: max |g| over 3-30 s = %.4f dB (bar < 0.3)\n", name(q), all);
    for (std::uint32_t b = 0; b < kBands; ++b) CHECK_LE(worst[b], 0.3 - 1e-9, "pink |g_b| dB");
    return 0;
}

// 8. Depth 0: output = input delayed by the latency. A null under -110 dB
// bounds THD+N and IMD under -110 dB as well (they are part of it).
int transparent_at_zero(Quality q) {
    const double rate = 48000.0;
    TonalTrimCore core;
    CHECK(core.prepare(rate, 2, q));
    Params p;
    p.depth = 0.0;
    core.set_params(p);
    const std::size_t n = static_cast<std::size_t>(2.0 * rate);
    Stereo in(n);
    const double a = std::pow(10.0, -1.0 / 20.0);
    for (std::size_t i = 0; i < n; ++i) {
        const double t = i / rate;
        in.l[i] = static_cast<float>(a * std::sin(2 * kPi * 1000.0 * t));
        // SMPTE IMD: 60 Hz and 7 kHz, 4:1.
        in.r[i] = static_cast<float>(a * (0.8 * std::sin(2 * kPi * 60.0 * t) + 0.2 * std::sin(2 * kPi * 7000.0 * t)));
    }
    Stereo out;
    run(core, in, out, fixed(100));
    const std::size_t lat = core.latency();
    for (int c = 0; c < 2; ++c) {
        const auto& x = c == 0 ? in.l : in.r;
        const auto& y = c == 0 ? out.l : out.r;
        double e = 0.0, s = 0.0;
        for (std::size_t i = lat + 4096; i < n; ++i) {
            const double d = static_cast<double>(y[i]) - x[i - lat];
            e += d * d;
            s += static_cast<double>(x[i - lat]) * x[i - lat];
        }
        const double null_db = 10.0 * std::log10(std::max(e, 1e-300) / s);
        std::printf("null %s %s: %.1f dB (bar < -110)\n", name(q), c == 0 ? "1 kHz" : "SMPTE", null_db);
        CHECK_LE(null_db, -110.0, "null vs delayed input, dB");
    }
    return 0;
}

double worst_ripple(FirApplier& fir, double rate, double expect_db) {
    double worst = 0.0;
    for (double f = 30.0; f <= 16000.0; f *= 1.02)
        worst = std::max(worst, std::fabs(db(fir.magnitude_at(0, f)) - expect_db));
    (void)rate;
    return worst;
}

// 8. Ripple of the realised curve: flat 0 dB and flat +2 dB within 0.05 dB.
// And an alternating +-3 dB curve never realised above 3 dB anywhere.
int ripple_and_ceiling(Quality q) {
    Geometry g;
    CHECK(make_geometry(48000.0, q, g));
    FirApplier fir;
    CHECK(fir.prepare(g.rate, g.fir_taps, g.conv_n, g.hop));
    const double r0 = worst_ripple(fir, g.rate, 0.0);
    std::array<double, kBands> flat{};
    flat.fill(2.0);
    fir.set_gains(0, flat);
    fir.commit();
    const double r2 = worst_ripple(fir, g.rate, 2.0);
    std::printf("ripple %s: 0 dB %.2e dB, +2 dB %.2e dB (bar < 0.05)\n", name(q), r0, r2);
    CHECK_LE(r0, 0.05, "ripple at 0 dB");
    CHECK_LE(r2, 0.05, "ripple at +2 dB");
    std::array<double, kBands> zig{};
    for (std::uint32_t b = 0; b < kBands; ++b) zig[b] = (b % 2) ? 3.0 : -3.0;
    fir.set_gains(0, zig);
    fir.commit();
    double peak = 0.0;
    for (double f = 20.0; f <= 23000.0; f *= 1.005) peak = std::max(peak, std::fabs(db(fir.magnitude_at(0, f))));
    std::printf("realised |curve| %s for +-3 dB zigzag: %.4f dB (bar <= 3)\n", name(q), peak);
    CHECK_LE(peak, 3.0 + 1e-6, "realised curve dB");
    return 0;
}

}  // namespace

int main() {
    int failures = 0;
    for (Quality q : {Quality::Live, Quality::High}) {
        failures += pink_stays_neutral(q);
        failures += transparent_at_zero(q);
        failures += ripple_and_ceiling(q);
    }
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
