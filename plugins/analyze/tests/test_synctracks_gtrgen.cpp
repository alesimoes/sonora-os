// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks, guitar: the generator's self-tests GG1 to GG6
// (brain/research/sync-tracks-guitar.md 8.1, as corrected by 0.7).
#include <cstdio>

#include "sync_gtr.h"
#include "sync_scenes.h"

using namespace sync_test;
using namespace sync_gtr;

namespace {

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

std::vector<float> high(const GtrPart& p, double s, std::uint64_t seed) { return high_gain(p, s, seed); }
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

// 0.7: compression itself. Every pick's velocity cut from 1.0 to 0.2 (14 dB)
// changes the held chord's 50 ms level by at most 3 dB; the level range
// across a re-pick stays within 3 dB. The crest factor is printed only (a
// cabinet filter after a clipper restores it: 8.3 dB is ordinary).
void gg2() {
    std::printf("GG2: high-gain held chord, re-picked; compression\n");
    const std::int64_t t1 = std::int64_t(0.5 * kRate), t2 = std::int64_t(2.0 * kRate);
    const auto render = [&](double vel, AmpOptions o) {
        GtrPart p;
        Rng r(3);
        strum(p, power_grip(0), t1, 0.0, true, vel, false, r);
        strum(p, power_grip(0), t2, 0.0, true, vel, false, r);
        for (auto& e : p.ev) e.vel = vel;  // exactly, not jittered
        return high_gain(p, 4.0, 12, o);
    };
    AmpOptions fixed;
    fixed.scale = 1.0;
    const auto loud = render(1.0, fixed), soft = render(0.2, fixed);
    const std::int64_t m = std::int64_t(1.0 * kRate), w50 = std::int64_t(0.05 * kRate);
    const double dl = rms_db(loud, m, m + w50) - rms_db(soft, m, m + w50);
    const auto x = render(0.8, AmpOptions{});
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
    std::printf("    14 dB less velocity: %.2f dB less level; crest %.2f dB (printed); range across the re-pick %.2f dB\n", dl,
                crest, hi - lo);
    CHECK(std::fabs(dl) <= 3.0);
    CHECK(hi - lo <= 3.0);
}

// The 2..8 kHz band over its own maximum in the 40 ms before, at a pick
// (printed only: M-G1 compares it with real stems).
void gg3() {
    std::printf("GG3: pick evidence under high gain (printed)\n");
    const Scene sc = make_scene();
    const Notes n = every(eighth_notes(sc), 2);
    const auto x = high(chords(n, true, 0.0, 13, false, 0.0), sc.seconds, 13);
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

// 0.2: on the old, exactly tuned generator the flux repeats at the root's
// period (E5 12.1 ms, A5 9.1 ms), asserted within one hop (1.33 ms). On
// `gtr` (strings a few cents apart) there is no period: printed only.
void gg4() {
    std::printf("GG4: flicker of a held power chord\n");
    const Scene sc = make_scene();
    const Notes e = eighth_notes(sc);
    for (int root : {0, 1}) {
        Notes one = every(e, 1000);
        one[0].pitch = root;
        auto x = silence(sc.seconds);
        guitar(x, one, false, 3);
        const double p = flux_period_ms(x, 2.0, 6.0), want = root ? 9.1 : 12.1;
        std::printf("    old guitar held %s: flux period %.2f ms (root period %.1f)\n", root ? "A5" : "E5", p, want);
        CHECK(std::fabs(p - want) <= 1.4);
    }
    std::printf("    gtr held E5: flux period %.2f ms (printed)\n", flux_period_ms(high(held(power_grip(0), 0.0), 8.0, 14), 1.5, 6.0));
}

// 0.7: at the high setting the idle noise is 25 to 40 dB under the played
// level; the gate (before the amplifier, keyed on the DI) takes the idle
// under -80 dBFS and does not touch a note's first 5 ms by more than 1 dB.
void gg5() {
    std::printf("GG5: idle amplifier noise, and the gate\n");
    GtrPart m;
    GtrEvent e;
    e.t = std::int64_t(0.2 * kRate);
    e.string = 0;
    e.muted = true;  // dies well before 2.6 s
    m.ev.push_back(e);
    AmpOptions open, gated;
    open.scale = gated.scale = 0.05;  // the same fixed gain, so the two are comparable
    gated.gate = true;
    const auto mo = high_gain(m, 3.0, 15, open), mg = high_gain(m, 3.0, 15, gated);
    const std::int64_t a = std::int64_t(2.6 * kRate), b = std::int64_t(2.99 * kRate);
    const std::int64_t p0 = e.t, p1 = e.t + std::int64_t(0.05 * kRate), f5 = e.t + std::int64_t(0.005 * kRate);
    const double played = rms_db(mo, p0, p1), idle = rms_db(mo, a, b), idle_g = rms_db(mg, a, b);
    const double first = rms_db(mo, p0, f5) - rms_db(mg, p0, f5);
    std::printf("    played %.1f dBFS, idle %.1f dBFS (%.1f dB under), gated idle %.1f dBFS, first 5 ms %.2f dB down\n", played,
                idle, played - idle, idle_g, first);
    CHECK(played - idle >= 25.0 && played - idle <= 40.0);
    CHECK(idle_g < -80.0);
    CHECK(first <= 1.0);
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
    gg1();
    gg2();
    gg3();
    gg4();
    gg5();
    gg6();
    return finish("analyze_synctracks_gtrgen");
}
