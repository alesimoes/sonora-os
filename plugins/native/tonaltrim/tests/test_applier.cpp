// SPDX-License-Identifier: GPL-3.0-or-later
//
// Plan §7 tests 5, 7 (zipper) and 9, and the applier's linear phase: the
// per-hop FIR swap leaves no hop-rate sidebands, the delay is the same
// under any curve, and the stereo modes do what they say.
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstring>
#include <vector>

#include "check.h"
#include "signals.h"
#include "sonora/dsp/fft.h"

using namespace sonora::tonaltrim;
using namespace tt_test;

namespace {

const char* name(Quality q) { return q == Quality::High ? "High" : "Live"; }

// 7. A 1 kHz sine through the applier while all 24 gains sweep +-3 dB at
// 0.5 Hz: every spectral line further than 50 Hz from the carrier is below
// -80 dBc (4-term Blackman-Harris, sidelobes -92 dB). A zipper would put
// lines at 1 kHz +- k * rate / hop (375 Hz). Faster gain moves are
// amplitude modulation by design, bounded by the attack times, not zipper.
int no_zipper(Quality q) {
    Geometry g;
    CHECK(make_geometry(48000.0, q, g));
    FirApplier fir;
    CHECK(fir.prepare(g.rate, g.fir_taps, g.conv_n, g.hop));
    const std::uint32_t fft_n = 65536;
    const std::size_t total = fft_n + 8 * g.conv_n + 48000;
    std::vector<double> x(total), y(total, 0.0), seg(g.conv_n, 0.0), out(g.hop);
    for (std::size_t i = 0; i < total; ++i) x[i] = 0.5 * std::sin(2 * kPi * 1000.0 * i / g.rate);
    std::array<double, kBands> gains{};
    for (std::size_t h = 0; (h + 1) * g.hop + g.conv_n <= total; ++h) {
        const double t = h * g.hop / g.rate;
        for (std::uint32_t b = 0; b < kBands; ++b) gains[b] = 3.0 * std::sin(2 * kPi * 0.5 * t + 0.3 * b);
        fir.set_gains(0, gains);
        std::copy(x.begin() + h * g.hop, x.begin() + h * g.hop + g.conv_n, seg.begin());
        fir.apply(0, seg.data(), out.data());
        fir.commit();
        std::copy(out.begin(), out.end(), y.begin() + h * g.hop + g.conv_n - g.hop);
    }
    sonora::dsp::Fft fft;
    CHECK(fft.prepare(fft_n));
    std::vector<std::complex<double>> s(fft_n);
    const std::size_t from = total - fft_n - g.conv_n;
    for (std::uint32_t i = 0; i < fft_n; ++i) {
        const double a = 2 * kPi * i / fft_n;
        const double w = 0.35875 - 0.48829 * std::cos(a) + 0.14128 * std::cos(2 * a) - 0.01168 * std::cos(3 * a);
        s[i] = {y[from + i] * w, 0.0};
    }
    fft.forward(s.data());
    double carrier = 0.0, spur = 0.0, spur_hz = 0.0;
    for (std::uint32_t k = 1; k < fft_n / 2; ++k) {
        const double hz = k * g.rate / fft_n, m = std::abs(s[k]);
        if (std::fabs(hz - 1000.0) <= 50.0) carrier = std::max(carrier, m);
        else if (m > spur) {
            spur = m;
            spur_hz = hz;
        }
    }
    const double dbc = db(spur / carrier);
    std::printf("zipper %s: worst line %.1f dBc at %.0f Hz (bar < -80)\n", name(q), dbc, spur_hz);
    CHECK_LE(dbc, -80.0, "zipper sideband dBc");
    return 0;
}

// The FIR's delay does not depend on the curve: under a strongly shaped
// curve the impulse response is symmetric about taps / 2.
int linear_phase_any_curve(Quality q) {
    Geometry g;
    CHECK(make_geometry(48000.0, q, g));
    FirApplier fir;
    CHECK(fir.prepare(g.rate, g.fir_taps, g.conv_n, g.hop));
    std::array<double, kBands> zig{};
    for (std::uint32_t b = 0; b < kBands; ++b) zig[b] = (b % 3) ? 2.5 : -3.0;
    fir.set_gains(0, zig);
    fir.commit();
    // An impulse at the newest sample of a segment: the hop's outputs then
    // hold h[0 .. hop-1]; slide it back to read the whole response.
    std::vector<double> h(g.fir_taps + 1, 0.0), seg(g.conv_n, 0.0), out(g.hop);
    for (std::uint32_t at = 0; at <= g.fir_taps; at += g.hop) {
        std::fill(seg.begin(), seg.end(), 0.0);
        seg[g.conv_n - 1 - at] = 1.0;
        fir.apply(0, seg.data(), out.data());
        // out[i] is y at segment index conv_n - hop + i = h[i - hop + 1 + at].
        for (std::uint32_t i = 0; i < g.hop; ++i) {
            const long k = static_cast<long>(i) - static_cast<long>(g.hop) + 1 + static_cast<long>(at);
            if (k >= 0 && k <= static_cast<long>(g.fir_taps)) h[k] = out[i];
        }
    }
    double asym = 0.0;
    const std::uint32_t c = g.fir_taps / 2;
    for (std::uint32_t k = 1; k < c; ++k) asym = std::max(asym, std::fabs(h[c - k] - h[c + k]));
    std::printf("linear phase %s: max |h[c-k] - h[c+k]| = %.2e, h[c] = %.4f\n", name(q), asym, h[c]);
    CHECK_LE(asym, 1e-12, "FIR asymmetry");
    return 0;
}

Stereo pink_bump_left(double seconds) {
    const double rate = 48000.0;
    const std::size_t n = static_cast<std::size_t>(seconds * rate);
    Stereo s(n);
    Pink pl(31), pr(32);
    BandPass bp(4000.0, 2.0, rate);
    for (std::size_t i = 0; i < n; ++i) {
        const double l = pl.next();
        s.l[i] = static_cast<float>(l + 2.0 * bp.next(l));  // +9.5 dB at 4 kHz, left only
        s.r[i] = static_cast<float>(pr.next());
    }
    return s;
}

// 5 and 9. Linked: one curve on both sides, so R = 0.5 L in gives R = 0.5 L
// out, L = R in gives L = R out bit for bit (no L-R created), and the 4 kHz
// excess on the left is cut. M/S: the side never moves past 1.5 dB.
int stereo_modes() {
    TonalTrimCore core;
    CHECK(core.prepare(48000.0, 2, Quality::Live));
    Params p;
    p.depth = 1.0;
    core.set_params(p);
    Stereo in = pink_bump_left(6.0);
    for (std::size_t i = 0; i < in.l.size(); ++i) in.r[i] = 0.5f * in.l[i];
    Stereo out;
    run(core, in, out, fixed(256));
    double worst = 0.0, peak = 0.0;
    for (std::size_t i = 0; i < out.l.size(); ++i) {
        worst = std::max(worst, std::fabs(double(out.r[i]) - 0.5 * out.l[i]));
        peak = std::max(peak, std::fabs(double(out.l[i])));
    }
    const double cut = core.gains(0)[band_near(4000.0)];
    std::printf("linked: max |R - L/2| = %.2e (peak %.2f), 4 kHz gain %.2f dB\n", worst, peak, cut);
    CHECK_LE(worst, 1e-6 * peak, "linked image error");
    CHECK(cut < -0.5);

    for (std::size_t i = 0; i < in.l.size(); ++i) in.r[i] = in.l[i];
    core.reset();
    run(core, in, out, fixed(333));
    CHECK(std::memcmp(out.l.data(), out.r.data(), out.l.size() * sizeof(float)) == 0);

    p.mid_side = true;
    core.reset();
    core.set_params(p);
    in = pink_bump_left(6.0);
    double side = 0.0, mid = 0.0;
    run(core, in, out, fixed(128), [&](std::size_t) {
        for (std::uint32_t b = 0; b < kBands; ++b) {
            side = std::max(side, std::fabs(core.gains(1)[b]));
            mid = std::max(mid, std::fabs(core.gains(0)[b]));
        }
    });
    std::printf("M/S: max |side g| = %.4f dB (bar <= 1.5), max |mid g| = %.4f dB (bar <= 3)\n", side, mid);
    CHECK(core.mid_side());
    CHECK(side <= kSideMaxRangeDb && side > 0.5);
    CHECK(mid <= kMaxRangeDb);
    return 0;
}

}  // namespace

int main() {
    int failures = 0;
    for (Quality q : {Quality::Live, Quality::High}) {
        failures += no_zipper(q);
        failures += linear_phase_any_curve(q);
    }
    failures += stereo_modes();
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
