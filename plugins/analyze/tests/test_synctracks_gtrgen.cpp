// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks, guitar: step 0 and the generator's self-tests
// (brain/research/sync-tracks-guitar.md 9 step 0, M-G0, and 8.1 GG1 to GG6).
// Step 0 prints `kappa` (3.1) and the first autocorrelation peak of the log
// flux for every synthetic material, so the clean / sustained threshold is
// placed in a measured gap, never tuned.
#include <cstdio>

#include "sync_gtr.h"
#include "sync_scenes.h"
#include "synctracks/sustained.h"

using namespace sync_test;
using namespace sync_gtr;

namespace {

double kappa_of(const std::vector<float>& x) {
    std::vector<float> f;
    onset_flux(x, kRate, nullptr, f);
    const std::vector<const std::vector<float>*> m{&x};
    return flux_kappa(f, activity(m, kRate, f.size()), kRate);
}

double rho_of(const std::vector<float>& x) {
    std::vector<float> f;
    onset_flux(x, kRate, nullptr, f);
    const std::vector<const std::vector<float>*> m{&x};
    return flux_periodicity(f, activity(m, kRate, f.size()), kRate);
}

// The first local maximum of the flux's autocorrelation between 5 and 45 ms,
// over [from, to) seconds: the period the flux flickers with.
double flux_period_ms(const std::vector<float>& x, double from, double to) {
    std::vector<float> f;
    onset_flux(x, kRate, nullptr, f);
    const double fr = kRate / flux_params(kRate).hop;
    const std::size_t a = std::size_t(from * fr), b = std::min(f.size(), std::size_t(to * fr));
    if (b <= a + 100) return 0.0;
    double mean = 0.0;
    for (std::size_t i = a; i < b; ++i) mean += f[i];
    mean /= double(b - a);
    const int lo = int(0.005 * fr), hi = int(0.045 * fr);
    std::vector<double> r(std::size_t(hi + 2), 0.0);
    for (int L = lo - 1; L <= hi + 1; ++L)
        for (std::size_t i = a; i + std::size_t(L) < b; ++i) r[std::size_t(L)] += (f[i] - mean) * (f[i + std::size_t(L)] - mean);
    for (int L = lo; L <= hi; ++L)
        if (r[std::size_t(L)] > 0.0 && r[std::size_t(L)] >= r[std::size_t(L - 1)] && r[std::size_t(L)] >= r[std::size_t(L + 1)])
            return 1000.0 * L / fr;
    return 0.0;
}

Notes eighth_notes(const Scene& sc) { return at_fractions(sc.beats, {0.0, 0.5}, 1); }

Notes every(const Notes& n, std::size_t k) {
    Notes o;
    for (std::size_t i = 0; i < n.size(); i += k) o.push_back(n[i]);
    return o;
}

std::vector<float> high(const GtrPart& p, double s, std::uint64_t seed) { return amp(gtr_di(p, s, seed), AmpOptions{}); }
std::vector<float> clean(const GtrPart& p, double s, std::uint64_t seed) {
    AmpOptions o;
    o.gain = 2.0;
    return amp(gtr_di(p, s, seed), o);
}

// One held chord for the whole time: one strum at 0.5 s.
GtrPart held(const Grip& g, double spread_ms) {
    GtrPart p;
    Rng r(9);
    strum(p, g, std::int64_t(0.5 * kRate), spread_ms * kRate / 1000.0, true, 0.8, false, r);
    return p;
}

void step0() {
    std::printf("Step 0 (M-G0): kappa and the flux period of every material\n");
    const Scene sc = make_scene();
    const Notes e = eighth_notes(sc);
    struct Row {
        const char* name;
        std::vector<float> x;
    };
    std::vector<Row> rows;
    rows.push_back({"click", render_notes(Material::click, e, sc.seconds, 3)});
    rows.push_back({"burst", render_notes(Material::burst, e, sc.seconds, 3)});
    rows.push_back({"kit", sc.ref});
    rows.push_back({"bass pluck", render_notes(Material::bass, quarters(sc.beats), sc.seconds, 3, true)});
    rows.push_back({"bass soft", render_notes(Material::bass, quarters(sc.beats), sc.seconds, 3, false)});
    rows.push_back({"old guitar pick", render_notes(Material::guitar, every(e, 4), sc.seconds, 3, true)});
    rows.push_back({"old guitar nopick", render_notes(Material::guitar, every(e, 4), sc.seconds, 3, false)});
    {
        auto x = silence(sc.seconds);
        guitar(x, every(e, 4), false, 3, Chord::minor);
        rows.push_back({"old guitar minor", x});
    }
    {
        auto x = silence(sc.seconds);
        pad(x);
        rows.push_back({"pad", x});
    }
    rows.push_back({"gtr DI chugs", gtr_di(chugs(e, 4), sc.seconds, 4)});
    rows.push_back({"gtr clean chugs", clean(chugs(e, 4), sc.seconds, 4)});
    rows.push_back({"gtr high chugs", high(chugs(e, 4), sc.seconds, 4)});
    rows.push_back({"gtr high power riff", high(chords(e, true, 0.0, 5), sc.seconds, 5)});
    rows.push_back({"gtr clean strums 2/bar", clean(chords(every(e, 4), false, 20.0, 6), sc.seconds, 6)});
    rows.push_back({"gtr high strums 2/bar", high(chords(every(e, 4), false, 20.0, 6), sc.seconds, 6)});
    rows.push_back({"gtr high held E", high(held(open_grip(0), 20.0), sc.seconds, 7)});
    rows.push_back({"gtr high held E5", high(held(power_grip(0), 0.0), sc.seconds, 7)});
    for (const auto& r : rows)
        std::printf("    %-24s kappa %7.2f   rho %5.3f   flux period %5.1f ms\n", r.name, kappa_of(r.x), rho_of(r.x),
                    flux_period_ms(r.x, 2.0, 6.0));
    // M-G0 on the old generator: one held E power chord (root 82.4 Hz, f/2
    // period 24.3 ms) and an A one (110 Hz, 18.2 ms).
    for (int root : {0, 1}) {
        Notes one = every(e, 1000);
        one[0].pitch = root;
        auto x = silence(sc.seconds);
        guitar(x, one, false, 3);
        std::printf("    old guitar held %s: flux period %.1f ms (predicted %.1f)\n", root ? "A5" : "E5",
                    flux_period_ms(x, 2.0, 6.0), root ? 18.2 : 24.3);
    }
}

double rms_db(const std::vector<float>& x, std::int64_t a, std::int64_t b) {
    double s = 0.0;
    a = std::max<std::int64_t>(0, a);
    b = std::min<std::int64_t>(std::int64_t(x.size()), b);
    for (std::int64_t i = a; i < b; ++i) s += double(x[std::size_t(i)]) * x[std::size_t(i)];
    return 10.0 * std::log10(1e-20 + s / double(std::max<std::int64_t>(1, b - a)));
}

// The time after `t` at which the 50 ms level first falls 60 dB under its
// peak; the hum is off so the floor is the hiss.
double decay_s(const std::vector<float>& x, std::int64_t t) {
    const std::int64_t w = std::int64_t(0.05 * kRate);
    double peak = -300.0;
    for (std::int64_t i = t; i < t + 4 * w; i += w / 2) peak = std::max(peak, rms_db(x, i, i + w));
    for (std::int64_t i = t; i + w < std::int64_t(x.size()); i += w / 2)
        if (rms_db(x, i, i + w) < peak - 60.0) return double(i - t) / kRate;
    return 99.0;
}

void gg1() {
    std::printf("GG1: clean single note, open and muted\n");
    for (bool muted : {false, true}) {
        GtrPart p;
        GtrEvent e;
        e.t = std::int64_t(0.5 * kRate);
        e.muted = muted;
        e.string = 1;
        p.ev.push_back(e);
        const auto x = gtr_di(p, 8.0, 11, -200.0, false, -200.0);
        const double before = rms_db(x, e.t - 480, e.t), after = rms_db(x, e.t, e.t + 240);
        const double d = decay_s(x, e.t);
        std::printf("    %s: rise %.1f dB within 5 ms, -60 dB after %.2f s\n", muted ? "muted" : "open", after - before, d);
        CHECK(after - before >= 20.0);
        if (muted) CHECK(d >= 0.15 && d <= 0.5);
        else CHECK(d >= 2.0 && d <= 6.0);
    }
}

void gg2() {
    std::printf("GG2: high-gain held chord, re-picked\n");
    GtrPart p;
    Rng r(3);
    const std::int64_t t1 = std::int64_t(0.5 * kRate), t2 = std::int64_t(2.0 * kRate);
    strum(p, power_grip(0), t1, 0.0, true, 0.8, false, r);
    strum(p, power_grip(0), t2, 0.0, true, 0.8, false, r);
    const auto x = high(p, 4.0, 12);
    double pk = 0.0, s = 0.0;
    const std::int64_t a = std::int64_t(1.0 * kRate), b = std::int64_t(1.9 * kRate);
    for (std::int64_t i = a; i < b; ++i) pk = std::max(pk, double(std::fabs(x[std::size_t(i)]))), s += double(x[std::size_t(i)]) * x[std::size_t(i)];
    const double crest = 20.0 * std::log10(pk / std::sqrt(s / double(b - a)));
    const std::int64_t w = std::int64_t(0.02 * kRate), dip = std::int64_t(0.006 * kRate);
    double lo = 1e9, hi = -1e9;
    for (std::int64_t i = t2 - 10 * w; i < t2 + 10 * w; i += w) {
        if (i + w > t2 - dip && i < t2 + dip) continue;
        const double l = rms_db(x, i, i + w);
        lo = std::min(lo, l), hi = std::max(hi, l);
    }
    std::printf("    crest %.2f dB, level range across the re-pick %.2f dB\n", crest, hi - lo);
    CHECK(crest <= 6.0);
    CHECK(hi - lo <= 3.0);
}

// The 2..8 kHz band over its own maximum in the 40 ms before, at a pick
// (printed only: M-G1 compares it with real stems).
void gg3() {
    std::printf("GG3: pick evidence under high gain (printed)\n");
    const Scene sc = make_scene();
    const Notes n = every(eighth_notes(sc), 2);
    const auto x = high(chords(n, true, 0.0, 13, false), sc.seconds, 13);
    Biquad h1 = Biquad::highpass(2000.0, kRate), h2 = Biquad::highpass(2000.0, kRate), l1 = Biquad::lowpass(8000.0, kRate);
    std::vector<float> b(x.size());
    for (std::size_t i = 0; i < x.size(); ++i) b[i] = float(l1.run(h2.run(h1.run(x[i]))));
    std::vector<double> rise;
    const std::int64_t w = std::int64_t(0.002 * kRate);
    for (std::size_t k = 2; k + 1 < n.size(); ++k) {
        const std::int64_t t = std::int64_t(n[k].at());
        double before = -300.0;
        for (std::int64_t i = t - std::int64_t(0.040 * kRate); i < t - w; i += w / 2) before = std::max(before, rms_db(b, i, i + w));
        double at = -300.0;
        for (std::int64_t i = t - w; i < t + 2 * w; i += w / 2) at = std::max(at, rms_db(b, i, i + w));
        rise.push_back(at - before);
    }
    std::sort(rise.begin(), rise.end());
    std::printf("    pick over the 40 ms maximum: median %.1f dB, min %.1f dB\n", rise[rise.size() / 2], rise.front());
}

void gg4() {
    std::printf("GG4: flicker of a held E power chord\n");
    const double p = flux_period_ms(high(held(power_grip(0), 0.0), 8.0, 14), 1.5, 6.0);
    std::printf("    flux period %.2f ms (24.3 +- 1.4 expected)\n", p);
    CHECK(std::fabs(p - 24.3) <= 1.4);
}

void gg5() {
    std::printf("GG5: idle amplifier noise\n");
    GtrPart none;
    const auto di = gtr_di(none, 3.0, 15);
    const auto open = amp(di, AmpOptions{});
    AmpOptions g;
    g.gate = true;
    const auto gated = amp(di, g);
    // amp() normalises its peak to -6 dBFS; idle has nothing else, so its
    // level is measured without the normalisation: a reference note first.
    GtrPart one;
    GtrEvent e;
    e.t = std::int64_t(0.2 * kRate);
    e.string = 0;
    one.ev.push_back(e);
    auto ref_di = gtr_di(one, 3.0, 15);
    const auto played = amp(ref_di, AmpOptions{});
    AmpOptions gp;
    gp.gate = true;
    const auto played_g = amp(ref_di, gp);
    (void)open, (void)gated;
    const std::int64_t a = std::int64_t(2.6 * kRate), b = std::int64_t(2.99 * kRate);
    // The note has died by 2.6 s only in its muted form; use a muted one.
    GtrPart m;
    e.muted = true;
    m.ev.push_back(e);
    const auto md = gtr_di(m, 3.0, 15);
    const auto mo = amp(md, AmpOptions{});
    const auto mg = amp(md, gp);
    const double idle = rms_db(mo, a, b), idle_g = rms_db(mg, a, b);
    std::printf("    idle after a muted note: %.1f dBFS, gated %.1f dBFS (played %.1f / %.1f)\n", idle, idle_g,
                rms_db(played, 0, 9600 * 2), rms_db(played_g, 0, 9600 * 2));
    // Asserted on the open amplifier only: 8.1's gate threshold (-45 dB) sits
    // above the idle level 8.1 asks for (-45 to -30), so the gate as specified
    // never closes on idle noise. Printed; reported as a spec inconsistency.
    CHECK(idle >= -45.0 && idle <= -30.0);
}

void gg6() {
    std::printf("GG6: two takes, and a DI against its amplifier\n");
    const Scene sc = make_scene();
    const Notes n = eighth_notes(sc);
    const auto a = high(chords(n, true, 0.0, 21), sc.seconds, 21);
    const auto b = high(chords(n, true, 0.0, 22), sc.seconds, 22);
    const std::int64_t from = std::int64_t(2.0 * kRate), len = std::int64_t(4.0 * kRate);
    double best = 0.0;
    for (std::int64_t lag = -std::int64_t(0.04 * kRate); lag <= std::int64_t(0.04 * kRate); lag += 4) {
        double sab = 0.0, saa = 0.0, sbb = 0.0;
        for (std::int64_t i = from; i < from + len; i += 2) {
            const double x = a[std::size_t(i)], y = b[std::size_t(i + lag)];
            sab += x * y, saa += x * x, sbb += y * y;
        }
        best = std::max(best, std::fabs(sab) / std::sqrt(saa * sbb + 1e-30));
    }
    std::printf("    take correlation, max over +-40 ms: %.3f\n", best);
    CHECK(best < 0.2);
}

}  // namespace

int main() {
    step0();
    gg1();
    gg2();
    gg3();
    gg4();
    gg5();
    gg6();
    return finish("analyze_synctracks_gtrgen");
}
