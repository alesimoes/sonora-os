// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks, guitars (brain/research/sync-tracks-guitar.md 8.2): the
// kappa switch leaves clean units byte-identical, the excess flux removes a
// periodic flicker, head detection per kind on `gtr`, and the alignment
// scenarios S12a, S12b (= G11) and S6 on `gtr`.
#include <cstdio>

#include "sync_gtr.h"
#include "sync_scenes.h"
#include "synctracks/guitar_curves.h"
#include "synctracks/guitar_heads.h"
#include "synctracks/sustained.h"

using namespace sync_test;
using namespace sync_gtr;

namespace {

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

bool same(const std::vector<Onset>& a, const std::vector<Onset>& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (a[i].peak != b[i].peak || a[i].start != b[i].start || a[i].end != b[i].end || a[i].strength != b[i].strength ||
            a[i].sigma != b[i].sigma || a[i].transient != b[i].transient || a[i].high_band != b[i].high_band)
            return false;
    return true;
}

double kappa_of(const std::vector<float>& x) {
    std::vector<float> f;
    onset_flux(x, kRate, nullptr, f);
    const std::vector<const std::vector<float>*> m{&x};
    return flux_kappa(f, activity(m, kRate, f.size()), kRate);
}

void clean_identical() {
    std::printf("Switch: clean units are detected byte for byte as before\n");
    const Scene sc = make_scene();
    const Notes e = at_fractions(sc.beats, {0.0, 0.5}, 1);
    const std::vector<std::pair<const char*, std::vector<float>>> rows = {
        {"click", render_notes(Material::click, e, sc.seconds, 3)},
        {"burst", render_notes(Material::burst, e, sc.seconds, 3)},
        {"kit", sc.ref},
        {"bass pluck", render_notes(Material::bass, quarters(sc.beats), sc.seconds, 3, true)},
        {"gtr high chugs", high(chugs(e, 4), sc.seconds, 4)},
        {"gtr clean strums", clean(chords(every(e, 4), false, 20.0, 6), sc.seconds, 6)}};
    for (const auto& r : rows) {
        const double k = kappa_of(r.second);
        std::vector<Onset> a, b;
        detect_onsets({r.second}, kRate, nullptr, a);
        detect_onsets_clean({r.second}, kRate, b);
        std::printf("    %-18s kappa %8.2f  %zu onsets  %s\n", r.first, k, a.size(), same(a, b) ? "identical" : "DIFFERENT");
        if (k >= kCleanKappa) CHECK(same(a, b));
    }
}

void excess_flux_periodic() {
    std::printf("XF: a periodic input of period <= the memory gives no excess\n");
    ExcessFlux ex;
    ex.prepare(64, 30);
    double late = 0.0;
    for (int n = 0; n < 400; ++n) {
        std::vector<double> f(64);
        for (int k = 0; k < 64; ++k) f[std::size_t(k)] = 1.0 + std::sin(2.0 * kPi * (n % 18) / 18.0 + 0.3 * k);
        const double x = ex.push(f);
        if (n >= 30) late = std::max(late, x);
    }
    std::vector<double> step(64, 5.0);
    const double jump = ex.push(step);
    std::printf("    largest XF after the memory filled %.3g, on a step %.3f\n", late, jump);
    CHECK(late == 0.0);
    CHECK(jump > 1.0);
}

struct Score {
    double recall = 0.0, precision = 0.0;
    std::size_t heads = 0;
};

Score score(const std::vector<Onset>& on, const std::vector<double>& truth, double win_ms) {
    Score s;
    const double w = frames(win_ms);
    std::size_t found = 0, good = 0;
    for (double t : truth)
        for (const Onset& o : on)
            if (o.strength >= 0.3f && std::fabs(o.peak - t) <= w) {
                ++found;
                break;
            }
    for (const Onset& o : on) {
        if (o.strength < 0.3f) continue;
        ++s.heads;
        for (double t : truth)
            if (std::fabs(o.peak - t) <= w) {
                ++good;
                break;
            }
    }
    s.recall = truth.empty() ? 1.0 : double(found) / double(truth.size());
    s.precision = s.heads ? double(good) / double(s.heads) : 1.0;
    return s;
}

std::vector<double> times(const Notes& n) {
    std::vector<double> t;
    for (const Note& x : n) t.push_back(x.at());
    return t;
}

void detect(const char* name, const std::vector<float>& x, const std::vector<double>& truth, double win_ms, double want) {
    std::vector<Onset> g, c;
    std::vector<HeadInfo> info;
    const std::vector<const std::vector<float>*> m{&x};
    guitar_heads(m, kRate, nullptr, g, info);
    detect_onsets_clean({x}, kRate, c);
    const Score sg = score(g, truth, win_ms), scl = score(c, truth, win_ms);
    std::size_t muted = 0, chord = 0;
    for (const auto& h : info) muted += (h.flags & kHeadMuted) != 0, chord += (h.flags & kHeadChordChange) != 0;
    std::printf("    %-26s kappa %6.2f | guitar heads %3zu recall %.2f precision %.2f (muted %zu, chord %zu) | clean %3zu "
                "recall %.2f precision %.2f   [%zu true]\n",
                name, kappa_of(x), sg.heads, sg.recall, sg.precision, muted, chord, scl.heads, scl.recall, scl.precision,
                truth.size());
    if (want > 0.0) CHECK(sg.recall >= want && sg.precision >= want);
}

void g1() {
    std::printf("G1: head detection per kind (guitar path vs the clean detector)\n");
    const Scene sc = make_scene();
    const Notes e = at_fractions(sc.beats, {0.0, 0.5}, 1);
    detect("G1a chugs, high gain", high(chugs(e, 4), sc.seconds, 4), times(e), 10.0, 0.97);
    detect("G1b power riff, high", high(chords(e, true, 0.0, 5), sc.seconds, 5), times(e), 10.0, 0.95);
    const Notes half = every(e, 4);
    detect("G1c strums 20 ms, clean", clean(chords(half, false, 20.0, 6), sc.seconds, 6), times(half), 10.0, 0.95);
    detect("G1c strums 20 ms, high", high(chords(half, false, 20.0, 6), sc.seconds, 6), times(half), 10.0, 0.95);
    {
        GtrPart p;
        Rng r(9);
        strum(p, open_grip(0), std::int64_t(0.5 * kRate), frames(20.0), true, 0.8, false, r);
        detect("G1f held E, high", high(p, sc.seconds, 7), {0.5 * kRate}, 10.0, 1.0);
    }
    {
        auto x = silence(sc.seconds);
        guitar(x, half, false, 3);
        detect("G11 old guitar, no pick", x, times(half), 25.0, 0.0);
    }
}

// Pipeline runs: the kit as reference and one guitar unit, with a control
// without deviations.
Pair run_gtr(const Scene& sc, const std::function<std::vector<float>(const Notes&)>& render, const Notes& n) {
    Pair p;
    for (int pass = 0; pass < 2; ++pass) {
        Renderer r;
        r.add("kit", sc.ref);
        r.add("unit", render(pass == 0 ? n : without_dev(n)));
        (pass == 0 ? p.run : p.control) = run(r, with_reference(r, "kit"));
    }
    return p;
}

void sustained_offsets(Notes& n) {
    const double step[] = {0.0, 5.0, -12.0, 25.0, -5.0};
    piecewise(n, [&](std::size_t i, const Note&) { return step[std::min<std::size_t>(4, i * 5 / n.size())]; });
}

void s12a() {
    std::printf("S12a: gtr high gain, ringing picked chords, piecewise +5 / -12 / +25 / -5 ms\n");
    const Scene sc = make_scene();
    Notes n = every(at_fractions(sc.beats, {0.0, 0.5}, 1), 4);
    sustained_offsets(n);
    const auto render = [&](const Notes& v) { return high(chords(v, true, 0.0, 41), sc.seconds, 41); };
    const Pair p = run_gtr(sc, render, n);
    describe(p.run, "unit");
    const SyncUnit* u = p.run.unit("unit");
    const SyncUnit* c = p.control.unit("unit");
    CHECK(u && u->applied && c);
    if (!u || !c) return;
    const Residuals r = residuals(n, *u, c, &n);
    print_residuals("S12a", r);
    CHECK(r.median <= 2.0);
    const auto x = render(n);
    const auto y = virtual_apply(x, *u);
    for (const auto& j : u->joins) {
        const JoinFigures f = measure(x, y, j);
        std::printf("    join at %.3f s: level %.2f dB, step %.2fx, kink %.2fx\n", double(j.at) / kRate, f.level, f.jump, f.kink);
        CHECK(f.level <= 1.5 && f.jump <= 2.0 && f.kink <= 2.2);
    }
}

void s12b() {
    std::printf("S12b (G11): old guitar, constant level, no pick, piecewise offsets\n");
    const Scene sc = make_scene();
    Notes n = every(at_fractions(sc.beats, {0.0, 0.5}, 1), 4);
    sustained_offsets(n);
    const auto render = [&](const Notes& v) {
        auto x = silence(sc.seconds);
        guitar(x, v, false, 5);
        return x;
    };
    const Pair p = run_gtr(sc, render, n);
    describe(p.run, "unit");
    const SyncUnit* u = p.run.unit("unit");
    CHECK(u != nullptr);
    if (!u) return;
    std::size_t wrong = 0, moved = 0;
    for (const Note& x : n) {
        const double s = shift_at(*u, x.at());
        if (std::fabs(ms(s)) < 0.5) continue;
        ++moved;
        if (std::fabs(ms(x.dev + s)) > 6.0) ++wrong;
    }
    std::printf("    %s: %zu notes moved, %zu of them left more than 6 ms from the truth\n", u->applied ? "applied" : "left alone",
                moved, wrong);
    CHECK(wrong == 0);
}

void s6_gtr() {
    std::printf("S6 gtr: high-gain strummed chords two a bar, jitter 12 ms (cut at 40)\n");
    const Scene sc = make_scene();
    Notes n = every(at_fractions(sc.beats, {0.0}), 2);
    jitter(n, 12.0, 40.0, 61);
    const auto render = [&](const Notes& v) { return high(chords(v, false, 15.0, 61), sc.seconds, 61); };
    const Pair p = run_gtr(sc, render, n);
    describe(p.run, "unit");
    const SyncUnit* u = p.run.unit("unit");
    const SyncUnit* c = p.control.unit("unit");
    CHECK(u && u->applied && c);
    if (!u || !c) return;
    const Residuals r = residuals(n, *u, c, &n);
    print_residuals("S6 gtr", r);
    CHECK(r.median <= 4.0);
    CHECK(r.within8 >= 0.85);
}

}  // namespace

int main() {
    clean_identical();
    excess_flux_periodic();
    g1();
    s12a();
    s12b();
    s6_gtr();
    return finish("analyze_synctracks_guitar");
}
