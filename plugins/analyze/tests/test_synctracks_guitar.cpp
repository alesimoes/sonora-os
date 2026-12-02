// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks, guitars (brain/research/sync-tracks-guitar.md 0.8): head
// detection per kind on `gtr` through the detector the pipeline runs
// (selector and repairs, 0.3 and 0.4), and the alignment scenarios S12a,
// S12b (= G11) and S6 on `gtr`. G12 is test_synctracks_gtrsel.
#include <cstdio>

#include "sync_gtr.h"
#include "sync_scenes.h"

using namespace sync_test;
using namespace sync_gtr;

namespace {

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

struct Score {
    double recall = 0.0, precision = 0.0;
    std::size_t heads = 0;
};

// 0.8: a head is found when it lies within max(10 ms, 2 sigma) of the truth.
Score score(const std::vector<Onset>& on, const std::vector<double>& truth, double win_ms) {
    Score s;
    const auto win = [&](const Onset& o) { return std::max(frames(win_ms), 2.0 * double(o.sigma)); };
    std::size_t found = 0, good = 0;
    for (double t : truth)
        for (const Onset& o : on)
            if (!o.beating && o.strength >= 0.3f && std::fabs(o.peak - t) <= win(o)) {
                ++found;
                break;
            }
    for (const Onset& o : on) {
        if (o.beating || o.strength < 0.3f) continue;  // 00.3: ignored as a foreign onset is
        ++s.heads;
        for (double t : truth)
            if (std::fabs(o.peak - t) <= win(o)) {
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

// The pipeline's detector against the existing one; `want` < 0: printed only.
// 00.3: a zone exists exactly when the support rule rejected an onset, so
// the rejections are the count with support off less the count with it on.
std::size_t rejections(const std::vector<float>& x, std::size_t with_support) {
    GuitarRepairs off;
    off.support = false;
    std::vector<Onset> v;
    detect_onsets({x}, kRate, nullptr, v, off);
    return v.size() >= with_support ? v.size() - with_support : 0;
}

std::size_t g_rejected = 0;

Score detect(const char* name, const std::vector<float>& x, const std::vector<double>& truth, double win_ms, double want) {
    std::vector<Onset> g, c;
    detect_onsets({x}, kRate, nullptr, g);
    detect_onsets_clean({x}, kRate, c);
    std::size_t beating = 0;
    for (const auto& o : g) beating += o.beating;
    g_rejected = rejections(x, g.size());
    std::printf("    %-30s support rejected %zu, beating ignored %zu\n", name, g_rejected, beating);
    const Score sg = score(g, truth, win_ms), scl = score(c, truth, win_ms);
    std::size_t chord = 0, added = 0;
    for (const auto& o : g) chord += o.chord_change, added += o.added;
    std::printf("    %-30s repaired %3zu recall %.2f precision %.2f (chord %zu, added %zu) | existing %3zu recall %.2f precision "
                "%.2f   [%zu true]\n",
                name, sg.heads, sg.recall, sg.precision, chord, added, scl.heads, scl.recall, scl.precision, truth.size());
    if (want > 0.0) CHECK(sg.recall >= want && sg.precision >= want);
    return sg;
}

// The detector's heads with zones (00.3), none ignored.
std::vector<Onset> heads_of(const std::vector<float>& x) {
    std::vector<Onset> g, out;
    detect_onsets({x}, kRate, nullptr, g);
    for (const Onset& o : g)
        if (!o.beating) out.push_back(o);
    return out;
}

// The chord-change picks of a riff (the grip differs from the one before)
// and its re-picks of a ringing chord.
void split_riff(const Notes& n, Notes& change, Notes& repick) {
    for (std::size_t k = 0; k < n.size(); ++k)
        (k == 0 || power_grip(n[k].pitch).fret[0] != power_grip(n[k - 1].pitch).fret[0] ? change : repick).push_back(n[k]);
}

void g1() {
    std::printf("G1: head detection per kind (the pipeline's detector vs the existing one)\n");
    const Scene sc = make_scene();
    const Notes e = at_fractions(sc.beats, {0.0, 0.5}, 1);
    detect("G1a chugs, high gain", high(chugs(e, 4), sc.seconds, 4), times(e), 10.0, 0.97);
    CHECK(g_rejected == 0);  // 00.3: zero zones on G1a
    {
        // 00.7: the corrected generator; every row printed, none asserted.
        const Notes r = repick_runs(e, 5);
        const auto x = high(chords(r, true, 0.0, 5, true, 0.0), sc.seconds, 5);
        Notes change, repick;
        split_riff(r, change, repick);
        const std::vector<Onset> g = heads_of(x);
        const std::size_t rej = rejections(x, [&] { std::vector<Onset> v; detect_onsets({x}, kRate, nullptr, v); return v.size(); }());
        std::printf("    G1b riff (corrected generator): support rejected %zu\n", rej);
        CHECK(rej == 0);  // 00.3: zero zones on G1b
        // Precision of each row is over the heads not matched by the other row's truth.
        std::vector<Onset> for_change, for_repick;
        const auto near_any = [&](const Onset& o, const Notes& n) {
            for (const Note& t : n)
                if (std::fabs(o.peak - t.at()) <= std::max(frames(10.0), 2.0 * double(o.sigma))) return true;
            return false;
        };
        for (const Onset& o : g) {
            if (!near_any(o, repick)) for_change.push_back(o);
            if (!near_any(o, change)) for_repick.push_back(o);
        }
        const Score sc1 = score(for_change, times(change), 10.0), sc2 = score(for_repick, times(repick), 10.0);
        std::size_t flagged = 0, found = 0;
        for (const Note& t : change)
            for (const Onset& o : g)
                if (o.strength >= 0.3f && std::fabs(o.peak - t.at()) <= std::max(frames(10.0), 2.0 * double(o.sigma))) {
                    ++found, flagged += o.chord_change;
                    break;
                }
        const double flag_share = found ? double(flagged) / double(found) : 0.0;
        std::printf("    G1b-change (riff, chord changes)  recall %.2f precision %.2f chord_change %.2f [%zu true]\n", sc1.recall,
                    sc1.precision, flag_share, change.size());
        std::printf("    G1b-repick (printed, M-G1)        recall %.2f precision %.2f [%zu true]\n", sc2.recall, sc2.precision,
                    repick.size());
    }
    {
        const Notes r = repick_runs(e, 5);
        detect("G1b riff, release 30 ms", high(chords(r, true, 0.0, 5), sc.seconds, 5), times(r), 10.0, -1.0);
    }
    // 0.8: scenes with fewer than 30 events run 24 s.
    const Scene sc24 = make_scene(120.0, 1, 24.0);
    const Notes half = every(at_fractions(sc24.beats, {0.0, 0.5}, 1), 4);
    // 00.7: clean printed (not a compressed unit); high: precision asserted,
    // recall printed (a missed strum is a missed correction, v2).
    detect("G1c strums 20 ms, clean", clean(chords(half, false, 20.0, 6), sc24.seconds, 6), times(half), 10.0, -1.0);
    CHECK(g_rejected == 0);
    const Score g1c = detect("G1c strums 20 ms, high", high(chords(half, false, 20.0, 6), sc24.seconds, 6), times(half), 10.0, -1.0);
    CHECK(g_rejected == 0);
    CHECK(g1c.precision >= 0.95);
    {
        GtrPart p;
        Rng r(9);
        strum(p, open_grip(0), std::int64_t(0.5 * kRate), frames(20.0), true, 0.8, false, r);
        const Score s = detect("G1f held E, high", high(p, 16.0, 7), {0.5 * kRate}, 10.0, -1.0);
        CHECK(s.recall >= 1.0 && s.heads <= 2);
    }
    {
        auto x = silence(sc24.seconds);
        guitar(x, half, false, 3);
        detect("G11 old guitar, no pick", x, times(half), 25.0, -1.0);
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

// 00.7: per piece, the truth it covers, its matches' sigma, the shift the
// fit wanted and the one applied (M-G19: why cuts were wanted).
void print_pieces(const Run& run, const Notes& n) {
    const UnitDiagnostics* d = run.diag_of("unit");
    if (!d) return;
    for (const Piece& p : d->pieces) {
        double sig = 0.0, lo = 1e9, hi = -1e9;
        for (std::size_t k = p.m_lo; k < p.m_hi && k < d->matches.size(); ++k) sig += d->matches[k].sigma;
        if (p.m_hi > p.m_lo) sig /= double(p.m_hi - p.m_lo);
        for (const Note& x : n)
            if (x.at() >= p.start && shift_at(d->pieces, x.at()) == p.shift) lo = std::min(lo, ms(x.dev)), hi = std::max(hi, ms(x.dev));
        std::printf("    piece at %6.3f s: true %+.1f..%+.1f ms, sigma %.1f ms, wanted %+.2f ms, applied %+.2f ms, %zu matches\n",
                    p.start / kRate, lo, hi, ms(sig), ms(p.want), ms(double(p.shift)), p.m_hi - p.m_lo);
    }
    for (const GuitarPhrase& ph : d->guitar.phrases)
        std::printf("    phrase %d at %.3f s: l0 %+.2f ms%s, matched %zu, inliers %zu, c %+.2f ms, se %.2f ms, rhythm %s, %s%s%s\n",
                    ph.phrase, ph.start / kRate, ms(ph.l0), ph.l0_ok ? "" : " (refused)", ph.matched, ph.inliers, ms(ph.c),
                    ms(ph.se), ph.rhythm ? "yes" : "no", ph.cut ? "cuts" : ph.known ? "offset only" : "left",
                    ph.reason.empty() ? "" : ": ", ph.reason.c_str());
}

void s12a() {
    std::printf("S12a: gtr high gain, ringing picked chords, piecewise +5 / -12 / +25 / -5 ms (00.7 restated)\n");
    const Scene sc = make_scene();
    Notes n = every(at_fractions(sc.beats, {0.0, 0.5}, 1), 4);
    sustained_offsets(n);
    const auto render = [&](const Notes& v) { return high(chords(v, true, 0.0, 41), sc.seconds, 41); };
    const Pair p = run_gtr(sc, render, n);
    describe(p.run, "unit");
    print_pieces(p.run, n);
    const SyncUnit* u = p.run.unit("unit");
    const SyncUnit* c = p.control.unit("unit");
    CHECK(u && u->applied && c);
    if (!u || !c) return;
    const Residuals r = residuals(n, *u, c, &n);
    print_residuals("S12a", r);
    // (a) pieces offset by >= 12 ms land within 2 ms; (b) every note within
    // 7.5 ms (2 sigma + the tolerance) and none more than 2 ms worse.
    std::size_t big_bad = 0, far = 0, worse = 0;
    for (std::size_t i = 0; i < n.size(); ++i) {
        const double res = std::fabs(r.per_note[i]), was = std::fabs(ms(n[i].dev));
        big_bad += was >= 12.0 && res > 2.0;
        far += res > 7.5;
        worse += res > was + 2.0;
    }
    std::printf("    S12a: >= 12 ms notes over 2 ms %zu, notes over 7.5 ms %zu, notes > 2 ms worse %zu\n", big_bad, far, worse);
    CHECK(big_bad == 0 && far == 0 && worse == 0);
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
    // 00.7: never a wrong correction: left alone, or moved as a whole within
    // 2 ms of the truth.
    std::printf("    %s: %zu notes moved, %zu of them left more than 6 ms from the truth\n", u->applied ? "applied" : "left alone",
                moved, wrong);
    CHECK(wrong == 0);
    CHECK(!u->applied || u->segments.size() == 1);
}

void s6_gtr() {
    std::printf("S6 gtr: high-gain strummed chords two a bar, jitter 12 ms (cut at 40), 24 s (00.7)\n");
    const Scene sc = make_scene(120.0, 1, 24.0);
    Notes n = every(at_fractions(sc.beats, {0.0}), 2);
    jitter(n, 12.0, 40.0, 61);
    const auto render = [&](const Notes& v) { return high(chords(v, false, 15.0, 61), sc.seconds, 61); };
    const Pair p = run_gtr(sc, render, n);
    describe(p.run, "unit");
    const SyncUnit* u = p.run.unit("unit");
    const SyncUnit* c = p.control.unit("unit");
    CHECK(u && u->applied && c);
    if (const UnitDiagnostics* d = p.run.diag_of("unit"); d && u && !u->applied)
        std::printf("    refused: R_m %.3f, n_eff %.1f, %zu matches\n", d->stats.rm, d->stats.n_eff, d->matches.size());
    // 0.8: per strum, the head each detector put nearest the truth.
    {
        const auto x = render(n);
        std::vector<Onset> g, e;
        detect_onsets({x}, kRate, nullptr, g);
        detect_onsets_clean({x}, kRate, e);
        const auto off = [](const std::vector<Onset>& v, double t) {
            double best = 1e9;
            for (const Onset& o : v)
                if (o.strength >= 0.3f && std::fabs(o.peak - t) < std::fabs(best)) best = o.peak - t;
            return ms(best);
        };
        std::printf("    per strum, head - first string (ms), existing -> repaired:");
        for (const Note& t : n) std::printf(" %+.1f>%+.1f", off(e, t.at()), off(g, t.at()));
        std::printf("\n");
    }
    if (!u || !c) return;
    const Residuals r = residuals(n, *u, c, &n);
    print_residuals("S6 gtr", r);
    CHECK(r.median <= 4.0);
    CHECK(r.within8 >= 0.85);
}

}  // namespace

int main() {
    g1();
    s12a();
    s12b();
    s6_gtr();
    return finish("poc_analyze_synctracks_guitar");
}
