// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks, sustained material and joins (validation S11 to S15;
// design 7, M2 and M3). Join figures are measured on the test's own
// virtual apply, never read from the report alone.
#include <cmath>
#include <cstdio>

#include "sync_scenes.h"

using namespace sync_test;

namespace {

double min_window_db(const std::vector<double>& y, std::int64_t from, std::int64_t to) {
    const std::int64_t w = std::int64_t(0.02 * kRate);
    double lo = 1e9;
    for (std::int64_t t = std::max<std::int64_t>(0, from); t + w <= std::min<std::int64_t>(std::int64_t(y.size()), to); t += w / 4) {
        double e = 0.0;
        for (std::int64_t i = t; i < t + w; ++i) e += y[std::size_t(i)] * y[std::size_t(i)];
        lo = std::min(lo, 10.0 * std::log10(std::max(e / double(w), 1e-20)));
    }
    return lo;
}

std::vector<double> as_double(const std::vector<float>& x) { return std::vector<double>(x.begin(), x.end()); }

// +5, -12, +25, -5 ms from the 1st, 2nd, 3rd and 4th fifth of the notes.
void sustained_offsets(Notes& n) {
    const double step[] = {0.0, 5.0, -12.0, 25.0, -5.0};
    piecewise(n, [&](std::size_t i, const Note&) { return step[std::min<std::size_t>(4, i * 5 / n.size())]; });
}

void check_sustained(Material m) {
    std::printf("S%d %s: piecewise +5 / -12 / +25 / -5 ms at four note changes\n", m == Material::bass ? 11 : 12,
                material_name(m));
    const Scene sc = make_scene();
    Notes n = m == Material::bass ? quarters(sc.beats) : at_fractions(sc.beats, {0.0, 0.5});
    if (m == Material::guitar) {  // one chord a half bar
        Notes h;
        for (std::size_t i = 0; i < n.size(); i += 4) h.push_back(n[i]);
        n = h;
    }
    sustained_offsets(n);
    const bool attack = m == Material::bass;  // pluck on; pick off
    Pair p;
    for (int pass = 0; pass < 2; ++pass) {
        Renderer r;
        r.add("kit", sc.ref);
        r.add("unit", render_notes(m, pass == 0 ? n : without_dev(n), sc.seconds, 5, attack));
        (pass == 0 ? p.run : p.control) = run(r, with_reference(r, "kit"));
    }
    describe(p.run, "unit");
    const SyncUnit* u = p.run.unit("unit");
    const SyncUnit* c = p.control.unit("unit");
    const UnitDiagnostics* d = p.run.diag_of("unit");
    // sync-tracks-guitar.md 00.7: the old `guitar` generator is the organ
    // case (low_u 0.56) and gets no guitar treatment; its S12 leg is S12b,
    // never a wrong correction (left alone passes). S12a runs on `gtr` in
    // test_synctracks_guitar.
    if (m == Material::guitar && u && !u->applied) {
        std::printf("    old guitar: left alone (S12b, 00.7)\n");
        return;
    }
    CHECK(u && u->applied && c && d);
    if (!u || !c || !d) return;
    std::printf("    onsets found %d (strong %zu) of %zu notes\n", u->onsets, d->strong, n.size());
    const Residuals r = residuals(n, *u, c, &n);
    print_residuals(material_name(m), r);
    CHECK(r.median <= 2.0);
    const auto x = render_notes(m, n, sc.seconds, 5, attack);
    const auto y = virtual_apply(x, *u);
    for (std::size_t k = 0; k < u->joins.size(); ++k) {
        const JoinFigures f = measure(x, y, u->joins[k]);
        std::printf("    join %zu at %.3f s: %s, %.1f ms, level %.2f dB, step %.2fx, kink %.2fx (report %.2f dB, %.2fx)\n", k,
                    double(u->joins[k].at) / kRate, join_case_name(d->joins[k].kase), ms(double(u->joins[k].crossfade)),
                    f.level, f.jump, f.kink, u->joins[k].level_db, u->joins[k].jump);
        CHECK(f.level <= 1.5 && f.jump <= 2.0 && f.kink <= 2.2);  // I4 on synthetic signals
        CHECK(u->joins[k].shape == SyncFade::s_curve);
        CHECK(std::fabs(f.level - u->joins[k].level_db) <= 0.2);
    }
    const std::int64_t from = std::int64_t(sc.beats.front()) + std::int64_t(0.1 * kRate);
    const std::int64_t to = std::int64_t(n.back().at());
    const double hole = min_window_db(as_double(x), from, to) - min_window_db(y, from, to);
    std::printf("    quietest 20 ms window: %.2f dB below the source's\n", hole);
    CHECK(hole <= 1.5);
}

void s13() {
    std::printf("S13: join types\n");
    const Scene sc = make_scene();
    Notes n = quarters(sc.beats);
    sustained_offsets(n);
    Renderer r;
    r.add("kit", sc.ref);
    const auto x = render_notes(Material::burst, n, sc.seconds, 131);
    r.add("unit", x);
    const Run run1 = run(r, with_reference(r, "kit"));
    describe(run1, "unit");
    const SyncUnit* u = run1.unit("unit");
    CHECK(u && u->applied && !u->joins.empty());
    if (!u) return;
    const auto src = onsets_of(x);
    for (const auto& j : u->joins) {
        CHECK(j.transient);
        CHECK(j.shape == SyncFade::s_curve);
        CHECK(j.crossfade >= std::int64_t(0.003 * kRate) && j.crossfade <= std::int64_t(0.010 * kRate));
        const double end = double(j.at - j.crossfade / 2 + j.crossfade);
        // the attack it precedes, as it sounds first
        double attack = 1e18;
        for (const Onset& o : src)
            if (o.start + double(std::min(j.left_offset, j.right_offset)) >= end - 1.0) {
                attack = o.start + double(std::min(j.left_offset, j.right_offset));
                break;
            }
        std::printf("    transient join: %.1f ms, ends %.2f ms before the attack's start\n", ms(double(j.crossfade)), ms(attack - end));
        CHECK(end <= attack);
    }
}

void s13_sustained() {
    std::printf("S13 sustained: in-phase joins 20 to 80 ms linear, splices 4 ms\n");
    const Scene sc = make_scene();
    Notes n = quarters(sc.beats);
    sustained_offsets(n);
    Renderer r;
    r.add("kit", sc.ref);
    r.add("unit", render_notes(Material::bass, n, sc.seconds, 5, true));
    const Run run1 = run(r, with_reference(r, "kit"));
    const UnitDiagnostics* d = run1.diag_of("unit");
    CHECK(d && !d->joins.empty());
    if (!d) return;
    int counts[3] = {0, 0, 0};
    for (const auto& j : d->joins) {
        ++counts[int(j.kase)];
        CHECK(j.join.crossfade > 0);
        CHECK(j.join.shape == SyncFade::s_curve);
        if (j.kase == JoinCase::in_phase)
            CHECK(j.join.crossfade >= std::int64_t(0.02 * kRate) &&
                  j.join.crossfade <= std::int64_t(0.08 * kRate));
        if (j.kase == JoinCase::splice) CHECK(j.join.crossfade <= std::int64_t(0.004 * kRate));
    }
    std::printf("    census: transient %d, in phase %d, splice %d\n", counts[0], counts[1], counts[2]);
}

void s14() {
    std::printf("S14: no room for a join\n");
    const Scene sc = make_scene();
    for (int part = 0; part < 2; ++part) {
        Notes n = quarters(sc.beats);
        const std::size_t k = 16;
        Note extra = n[k];
        extra.time = n[k].time + frames(part == 0 ? 9.0 : 5.0);
        n.insert(n.begin() + std::ptrdiff_t(k + 1), extra);
        const double change = part == 0 ? 6.0 : 40.0;
        piecewise(n, [&](std::size_t i, const Note&) { return i > k ? change : 0.0; });
        Renderer r;
        r.add("kit", sc.ref);
        const auto x = render_notes(Material::burst, n, sc.seconds, 141);
        r.add("unit", x);
        const Run run1 = run(r, with_reference(r, "kit"));
        describe(run1, "unit");
        const SyncUnit* u = run1.unit("unit");
        const UnitDiagnostics* d = run1.diag_of("unit");
        CHECK(u && d);
        if (!u || !d) continue;
        for (const auto& j : u->joins) CHECK(join_note(n, j) != k + 1);
        bool wanted = false;
        for (const auto& pc : d->pieces) wanted = wanted || (pc.onset != SIZE_MAX && std::fabs(pc.start - n[k + 1].at()) < 0.012 * kRate);
        std::printf("    part %d: %zu joins, %d skipped, wanted cuts %d, a cut left at the close note %d\n", part + 1,
                    u->joins.size(), d->skipped_joins, d->wanted_cuts, int(wanted));
        CHECK(!wanted || d->skipped_joins > 0);
        double ratio = 0.0;
        CHECK(attacks_kept(x, *u, ratio));
        std::printf("    part %d: attack count %.3f\n", part + 1, ratio);
        CHECK(ratio == 1.0);
    }
}

void s15() {
    std::printf("S15: replay guard, burst tau 120 ms, +30 ms at every other bar\n");
    const Scene sc = make_scene();
    Notes n = quarters(sc.beats);
    for (Note& x : n) x.tau = 0.12;
    piecewise(n, [&](std::size_t i, const Note&) { return (i / 4) % 2 ? 30.0 : 0.0; });
    Renderer r;
    r.add("kit", sc.ref);
    const auto x = render_notes(Material::burst, n, sc.seconds, 151);
    r.add("unit", x);
    const Run run1 = run(r, with_reference(r, "kit"));
    describe(run1, "unit");
    const SyncUnit* u = run1.unit("unit");
    CHECK(u && u->applied);
    if (!u) return;
    double ratio = 0.0;
    CHECK(attacks_kept(x, *u, ratio));
    CHECK(ratio == 1.0);
    const auto src = onsets_of(x);
    int later = 0;
    for (const auto& j : u->joins) {
        if (j.right_offset <= j.left_offset) continue;
        ++later;
        const double a0 = double(j.at - j.crossfade / 2), a1 = a0 + double(j.crossfade);
        const double r0 = a0 - double(j.right_offset), r1 = a1 - double(j.left_offset);  // played twice
        for (const Onset& o : src)
            if (o.strength >= 0.5) CHECK(!(o.start < r1 && o.end > r0));
    }
    std::printf("    %d later joins, attack count %.3f\n", later, ratio);
}

}  // namespace

// S10b: the kink measure itself (design 7.6). A 5 ms join inside a steady
// low note, the two sides T0/6 apart (rho = cos 60 deg = 0.5): the S-curve
// reads within its bound of 2, the linear fade's corners still over 2.5.
void s10b() {
    std::printf("S10b: kink of a 5 ms join on a 41 Hz and a 60 Hz note, rho 0.5\n");
    for (const double hz : {41.0, 60.0}) {
        const std::size_t n = std::size_t(kRate);
        std::vector<float> x(n);
        for (std::size_t t = 0; t < n; ++t) x[t] = float(0.5 * std::sin(2.0 * 3.14159265358979323846 * hz * double(t) / kRate));
        SyncUnit u;
        u.segments.resize(2);
        u.segments[1].offset = std::int64_t(std::llround(kRate / hz / 6.0));
        u.segments[1].start = std::int64_t(kRate / 2);
        SyncJoin j;
        j.at = std::int64_t(kRate / 2);
        j.left_offset = 0;
        j.right_offset = u.segments[1].offset;
        j.crossfade = std::int64_t(0.005 * kRate);
        double k[2] = {0.0, 0.0};
        for (int shape = 0; shape < 2; ++shape) {
            j.shape = shape == 0 ? SyncFade::s_curve : SyncFade::linear;
            u.joins = {j};
            k[shape] = measure(x, virtual_apply(x, u), j).kink;
        }
        std::printf("    %.0f Hz: S-curve kink %.2f, linear kink %.2f\n", hz, k[0], k[1]);
        CHECK(k[0] <= 2.0);
        CHECK(k[1] > 2.5);
    }
}

int main(int argc, char** argv) {
    // S14 is a proof-of-concept scenario (ADR-0353 amendment, owner
    // 2026-12-01): part 1 counted 1.034 attacks (a close pair 9 ms apart
    // read twice after the join, measured 2026-12-01). Same bounds.
    if (poc_mode(argc, argv)) {
        s14();
        return finish("poc_analyze_synctracks_joins");
    }
    s10b();
    check_sustained(Material::bass);
    check_sustained(Material::guitar);
    s13();
    s13_sustained();
    s15();
    return finish("analyze_synctracks_joins");
}
