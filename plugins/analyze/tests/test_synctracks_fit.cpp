// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks, performance timing (validation S6 to S10; design 6.4 and
// 6.6, M1 and M9): a live part's note-to-note scatter is corrected, not
// only a constant offset. S6 is the test written first: the first
// analysis's running median left such a part alone (design 6.1).
#include <cmath>
#include <cstdio>

#include "sync_scenes.h"
#include "synctracks/sync_math.h"

using namespace sync_test;

namespace {

constexpr double kMinPiece = 0.75 * 0.5 * kRate;  // 0.75 beat at 120 bpm

// The share of qualifying out-of-tolerance notes that start a piece of
// their own: a join right before them.
double cut_share(const Notes& n, const SyncUnit& u, double tol_ms) {
    const auto alone = standalone(n, kMinPiece);
    std::size_t want = 0, got = 0;
    for (std::size_t i = 0; i < n.size(); ++i) {
        if (!alone[i] || std::fabs(ms(n[i].dev)) <= tol_ms) continue;
        ++want;
        for (const auto& j : u.joins) got += join_note(n, j) == i;
    }
    return want ? double(got) / double(want) : 1.0;
}

bool pieces_long_enough(const UnitDiagnostics& d) {
    for (std::size_t k = 2; k < d.pieces.size(); ++k)
        if (d.pieces[k].start - d.pieces[k - 1].start < kMinPiece) return false;
    return true;
}

// Free notes, truth residuals and the all-notes bound shared by S6 and S6b
// (validation section 1 and S6, 54fa0e7e2).
void free_note_bounds(const char* what, const Notes& n, const Pair& p, double med, double within, double lim,
                      double all_notes) {
    const auto free = standalone(n, kMinPiece);
    const double share = double(std::count(free.begin(), free.end(), true)) / double(n.size());
    const TruthResiduals t = truth_residuals(n, p.run, p.control, free);
    std::printf("    free notes %.0f %%, eligible %zu of %zu, used %zu, excluded %zu\n", 100.0 * share, t.eligible, t.notes,
                t.used, t.excluded);
    print_residuals(what, t.r);
    CHECK(t.exclusions_ok());
    // No guard for zero free notes: S6b's dense part has none, and a bound
    // with nothing to measure fails rather than passes (question in the
    // ADR-0353 amendments).
    CHECK(t.used > 0);
    CHECK(t.r.median <= med);
    CHECK((lim == 3.0 ? t.r.within3 : t.r.within8) >= within);
    // The all-notes bound on the test's own RMS (ruling 2026-12-01).
    const TruthResiduals all = truth_residuals(n, p.run, p.control, std::vector<bool>(n.size(), true));
    const UnitDiagnostics* d = p.run.diag_of("unit");
    std::printf("    all notes: truth RMS %.2f -> %.2f ms, ratio %.2f (bound %.2f); report dev %.2f -> %.2f ms\n",
                all.rms_before, all.rms_after, all.ratio(), all_notes, d ? ms(d->stats.dev) : 0.0, d ? ms(d->dev_after) : 0.0);
    CHECK(all.used > 0 && all.rms_after <= all_notes * all.rms_before);
    (void)share;
}

void s6(Material m) {
    std::printf("S6 %s: quarters with a syncopated sixteenth, jitter 12 ms (cut at 40)\n", material_name(m));
    const Scene sc = make_scene();
    Notes n = m == Material::guitar ? at_fractions(sc.beats, {0.0}) : quarters_syncopated(sc.beats);
    if (m == Material::guitar) {  // two chords a bar
        Notes two;
        for (std::size_t i = 0; i < n.size(); i += 2) two.push_back(n[i]);
        n = two;
    }
    if (m == Material::burst) levels(n, 6.0, 62);
    jitter(n, 12.0, 40.0, 61);
    const Pair p = run_pair(sc, m, n, tight(), true);
    describe(p.run, "unit");
    const SyncUnit* u = p.run.unit("unit");
    // sync-tracks-guitar.md 00.7: S6's guitar leg runs on `gtr` at 24 s
    // (test_synctracks_guitar); the old `guitar` generator is the organ case
    // and may only be left alone or corrected, never moved wrong.
    if (m == Material::guitar && p.run.ok && u && !u->applied) {
        std::printf("    old guitar: left alone (00.7)\n");
        return;
    }
    CHECK(p.run.ok && u && u->applied);
    if (!u || !u->applied) return;
    const auto free = standalone(n, kMinPiece);
    CHECK(double(std::count(free.begin(), free.end(), true)) >= 0.6 * double(n.size()));
    const UnitDiagnostics* dg = p.run.diag_of("unit");
    std::printf("    rhythm test: R_m %.3f, n %.1f\n", dg ? dg->stats.rm : 0.0, dg ? dg->stats.n_eff : 0.0);
    CHECK(dg && dg->stats.rm >= 0.6);
    if (m == Material::burst)
        free_note_bounds(material_name(m), n, p, 1.5, 0.9, 3.0, 0.6);
    else
        free_note_bounds(material_name(m), n, p, 4.0, 0.85, 8.0, 0.6);
    const double cuts = cut_share(n, *u, 1.5);
    std::printf("    cuts at %.0f %% of the qualifying notes, %zu joins\n", 100.0 * cuts, u->joins.size());
    CHECK(cuts >= 0.6);
    double ratio = 0.0;
    CHECK(attacks_kept(render_notes(m, n, sc.seconds, 5), *u, ratio));
    std::printf("    attack count %.3f\n", ratio);
    if (m != Material::guitar) CHECK(ratio == 1.0);
    for (const auto& j : p.run.diag_of("unit")->joins) CHECK(j.passed);
    CHECK(pieces_long_enough(*p.run.diag_of("unit")));
}

// The share of beats whose shared deviation differs from the previous
// beat's by more than the tolerance that start a piece: a join at the
// beat's first note (S6b).
double beat_cut_share(const Notes& n, const std::vector<double>& beats, const std::vector<double>& shared,
                      const SyncUnit& u, double tol_ms) {
    std::size_t want = 0, got = 0;
    for (std::size_t k = 1; k + 1 < beats.size(); ++k) {
        if (std::fabs(shared[k] - shared[k - 1]) <= tol_ms) continue;
        std::size_t first = n.size();
        for (std::size_t i = 0; i < n.size() && first == n.size(); ++i)
            if (n[i].time >= beats[k]) first = i;
        if (first == n.size()) continue;
        ++want;
        for (const auto& j : u.joins) got += join_note(n, j) == first;
    }
    return want ? double(got) / double(want) : 1.0;
}

// Validation S6b (822db682f): the dense bassline played human(12 ms, 3 ms);
// the bounds are on all matched notes (section 1, dense).
void s6b() {
    std::printf("S6b: dense bassline, burst, human(12 ms, 3 ms)\n");
    const Scene sc = make_scene();
    Notes n = dense_bassline(sc.beats, 6);
    levels(n, 6.0, 62);
    std::vector<double> shared;
    human({&n}, sc.beats, 12.0, 3.0, 61, &shared);
    const Pair p = run_pair(sc, Material::burst, n, tight(), true);
    describe(p.run, "unit");
    const SyncUnit* u = p.run.unit("unit");
    CHECK(p.run.ok && u && u->applied);
    if (!u || !u->applied) return;
    dense_bounds("dense burst", n, p, 3.0);
    const UnitDiagnostics* d = p.run.diag_of("unit");
    std::printf("    matched share %.2f (bound 0.9)\n", d ? d->stats.share : 0.0);
    CHECK(d && d->stats.share >= 0.9);
    const double cuts = beat_cut_share(n, sc.beats, shared, *u, 1.5);
    std::printf("    cuts at %.0f %% of the beats whose shared deviation steps (bound 60)\n", 100.0 * cuts);
    CHECK(cuts >= 0.6);
}

// Validation S6c (822db682f, ruling 2026-12-01): independent jitter on dense
// notes, the limit of cut-and-slide stated. One shift for k notes that err
// independently leaves sqrt(1 - 1/k) of the scatter at best (0.71 to 0.87
// here), so the truth ratio is at least 0.6 (a smaller figure means the
// measure is wrong) and at most 1.0; the outcome follows I10 on the
// report's own dev. Printed at min_piece_beats 0.75 and 0.25.
void s6c_ratio(const Scene& sc, const Notes& n, double min_piece_beats) {
    SyncSettings s = tight();
    s.min_piece_beats = min_piece_beats;
    const Pair p = run_pair(sc, Material::burst, n, s, true);
    const SyncUnit* u = p.run.unit("unit");
    const UnitDiagnostics* d = p.run.diag_of("unit");
    CHECK(p.run.ok && u && d);
    if (!u || !d) return;
    const TruthResiduals t = truth_residuals(n, p.run, p.control, std::vector<bool>(n.size(), true));
    const double report = d->stats.dev > 0.0 ? d->dev_after / d->stats.dev : 0.0;
    std::printf("    min_piece_beats %.2f: %s (%s); truth RMS %.2f -> %.2f ms, ratio %.2f; report dev %.2f -> %.2f ms, ratio %.2f\n",
                min_piece_beats, u->applied ? "applied" : "left alone", u->reason.c_str(), t.rms_before, t.rms_after,
                t.ratio(), ms(d->stats.dev), ms(d->dev_after), report);
    CHECK(t.used > 0);
    // (a) at the default only: at 0.25 beat a piece may hold one note, and
    // sqrt(1 - 1/k) is 0 for k = 1 (ADR-0353 amendments).
    if (min_piece_beats >= 0.75) CHECK(t.ratio() >= 0.6);
    CHECK(t.ratio() <= 1.0);
    if (u->applied) CHECK(report <= 0.8);
    if (!u->applied) CHECK(report >= 0.8 || d->confidence < kSyncMinConfidence || d->skipped_joins > 0);
}

void s6c() {
    std::printf("S6c: dense bassline, burst, independent jitter 12 ms per note\n");
    const Scene sc = make_scene();
    Notes n = dense_bassline(sc.beats, 6);
    levels(n, 6.0, 62);
    jitter(n, 12.0, 40.0, 63);
    s6c_ratio(sc, n, 0.75);
    s6c_ratio(sc, n, 0.25);
}

Notes s6_burst_notes(const Scene& sc, double bias_ms, double sd) {
    Notes n = quarters_syncopated(sc.beats);
    levels(n, 6.0, 62);
    jitter(n, sd, 40.0, 71);
    offset(n, bias_ms);
    return n;
}

void s7(bool keep) {
    std::printf("S7%s: bias +15 ms, jitter 8 ms, keep_feel %s\n", keep ? "" : "b", keep ? "on" : "off");
    const Scene sc = make_scene();
    // The bias is the scenario's +15 ms: the jitter is centred on its own
    // median so that a seed's sample median (+5.8 ms for seed 71 over these
    // notes, measured 2026-12-01) does not pose as detector bias.
    Notes n = s6_burst_notes(sc, 0.0, 8.0);
    std::vector<double> devs;
    for (const Note& x : n) devs.push_back(x.dev);
    std::nth_element(devs.begin(), devs.begin() + std::ptrdiff_t(devs.size() / 2), devs.end());
    const double centre = devs[devs.size() / 2];
    for (Note& x : n) x.dev = std::round(x.dev - centre + frames(15.0));
    SyncSettings s = tight();
    if (keep) s.keep_feel = {1};  // run_pair names the unit
    const Pair p = run_pair(sc, Material::burst, n, s, false);
    describe(p.run, "unit");
    const SyncUnit* u = p.run.unit("unit");
    const UnitDiagnostics* d = p.run.diag_of("unit");
    CHECK(u && u->applied && d);
    if (!u || !d) return;
    const Residuals r = residuals(n, *u, nullptr, nullptr);
    std::vector<double> signed_res = r.per_note;
    std::sort(signed_res.begin(), signed_res.end());
    const double med = signed_res[signed_res.size() / 2];
    std::printf("    median deviation after %+.2f ms, bias %.2f ms, dev %.2f -> %.2f ms\n", med, ms(d->stats.bias),
                ms(d->stats.dev), ms(d->dev_after));
    // The per-note control (validation S7): the bias the matched notes
    // really carry, their true deviations' weighted median, which a seed's draw
    // moves off the scenario's +15 ms; asserted near 15 as well.
    std::vector<double> truth, tw;
    for (const auto& m : d->matches) {
        std::size_t b = 0;
        for (std::size_t i = 0; i < n.size(); ++i)
            if (std::fabs(n[i].at() - m.at) < std::fabs(n[b].at() - m.at)) b = i;
        truth.push_back(ms(n[b].dev));
        tw.push_back(m.weight);
    }
    // Weighted as the report weights its matches (design 6.3): heads count
    // more, so the control is the same weighted median of the true values.
    const double control = truth.empty() ? 15.0 : sonora::analyze::synctracks::weighted_median(truth, tw);
    std::printf("    the matched notes' true bias %+.2f ms\n", control);
    CHECK(std::fabs(control - 15.0) <= 3.0);
    CHECK(std::fabs(ms(d->stats.bias) - control) <= 1.5);
    if (keep) {
        CHECK(std::fabs(med - control) <= 1.5);
        // The test's own unweighted RMS about the feel (ruling 2026-12-01).
        double sb = 0.0, sa = 0.0;
        for (std::size_t i = 0; i < n.size(); ++i) {
            const double e = ms(n[i].dev) - control, a = r.per_note[i] - control;
            sb += e * e, sa += a * a;
        }
        std::printf("    about the feel: RMS %.2f -> %.2f ms (bound 0.4)\n", std::sqrt(sb / double(n.size())),
                    std::sqrt(sa / double(n.size())));
        CHECK(sa <= 0.16 * sb);
    } else {
        CHECK(std::fabs(med) <= 1.5);
    }
}

// Validation S8 (54fa0e7e2): strength scales each piece after the fit, so
// the run at 0.5 cuts where the run at 1.0 does and each piece moves half
// as far, within one frame; a note's residual is dev + 0.5 * D_piece.
void s8() {
    std::printf("S8: strength 0.5 against the same run at 1.0\n");
    const Scene sc = make_scene();
    const Notes n = s6_burst_notes(sc, 0.0, 12.0);
    SyncSettings s = tight();
    s.strength = 0.5;
    const Pair half = run_pair(sc, Material::burst, n, s, false);
    const Pair whole = run_pair(sc, Material::burst, n, tight(), false);
    describe(half.run, "unit");
    const SyncUnit* u = half.run.unit("unit");
    const UnitDiagnostics* dh = half.run.diag_of("unit");
    const UnitDiagnostics* dw = whole.run.diag_of("unit");
    CHECK(u && u->applied && dh && dw);
    if (!u || !dh || !dw) return;
    std::printf("    cuts wanted %d at 0.5, %d at 1.0; pieces %zu and %zu\n", dh->wanted_cuts, dw->wanted_cuts,
                dh->pieces.size(), dw->pieces.size());
    CHECK(dh->wanted_cuts == dw->wanted_cuts);
    std::size_t same = 0;
    double worst = 0.0;
    for (std::size_t i = 0; i < dh->pieces.size(); ++i)
        for (std::size_t j = 0; j < dw->pieces.size(); ++j) {
            if (dh->pieces[i].start != dw->pieces[j].start) continue;
            ++same;
            const double h = double(dh->pieces[i].shift - dh->slack[i]);
            const double w = double(dw->pieces[j].shift - dw->slack[j]);
            worst = std::max(worst, std::fabs(h - std::round(0.5 * w)));
        }
    std::printf("    %zu pieces in common, worst |d - round(D/2)| %.0f frame(s)\n", same, worst);
    // After joins a piece may differ only where a join skipped at 1.0 is
    // feasible at 0.5: every piece of the 1.0 run is still there.
    CHECK(same == dw->pieces.size());
    CHECK(worst <= 1.0);
}

// Validation S9 (54fa0e7e2): pieces within the tolerance of each other
// merge (6.6), so a clear matched free note ends within the tolerance plus
// rounding; the matched share keeps that from passing by going unmatched.
void s9() {
    std::printf("S9: tolerance 5 ms\n");
    const Scene sc = make_scene();
    const Notes n = s6_burst_notes(sc, 0.0, 12.0);
    SyncSettings s = tight();
    s.tolerance_ms = 5.0;
    const Pair p = run_pair(sc, Material::burst, n, s, true);
    describe(p.run, "unit");
    const SyncUnit* u = p.run.unit("unit");
    const UnitDiagnostics* d = p.run.diag_of("unit");
    CHECK(u && u->applied && d);
    if (!u || !d) return;
    for (const auto& pc : d->pieces) {
        bool all_small = true, one_big = false;
        for (std::size_t k = pc.m_lo; k < pc.m_hi; ++k) {
            const double e = std::fabs(ms(d->matches[k].delta));
            all_small = all_small && e < 5.0;
            one_big = one_big || e > 5.0;
        }
        if (pc.m_hi > pc.m_lo && all_small) CHECK(pc.shift == 0);
        if (pc.shift != 0) CHECK(one_big);
    }
    const TruthResiduals t = truth_residuals(n, p.run, p.control, standalone(n, kMinPiece), true);
    print_residuals("clear free notes", t.r);
    std::printf("    matched share %.2f, worst %.2f ms (bound 5.25)\n", d->stats.share, t.r.max);
    if (t.r.max > 5.25) {  // name the notes, with their piece, before failing
        const auto free = standalone(n, kMinPiece);
        for (std::size_t i = 0; i < n.size(); ++i) {
            const Match* m = match_near(*d, n[i].at(), 720.0);
            if (!free[i] || !m) continue;
            const double r = ms(n[i].dev + double(shift_at(*u, n[i].at())));
            if (std::fabs(r) <= 5.0) continue;
            std::printf("    note %zu at %.3f s: dev %+.2f, shift %+.2f, conf %.2f, delta %+.2f\n", i, n[i].at() / kRate,
                        ms(n[i].dev), ms(double(shift_at(*u, n[i].at()))), m->conf, ms(m->delta));
            for (const auto& pc : d->pieces)
                if (pc.start <= n[i].at() && (pc.m_hi == 0 || d->matches[pc.m_hi - 1].at >= n[i].at()))
                    for (std::size_t k = pc.m_lo; k < pc.m_hi; ++k)
                        std::printf("      piece %+.2f: match %.3f s delta %+.2f conf %.2f\n", ms(double(pc.shift)),
                                    d->matches[k].at / kRate, ms(d->matches[k].delta), d->matches[k].conf);
        }
    }
    CHECK(t.r.max <= 5.25);
    CHECK(d->stats.share >= 0.9);
}

void s10(Material m) {
    std::printf("S10 %s: one note 35 ms late among notes within 1 ms\n", material_name(m));
    const Scene sc = make_scene();
    Notes n = quarters(sc.beats);
    jitter(n, 0.4, 1.0, 101);
    const std::size_t late = 12;
    n[late].dev += frames(35.0);
    const Pair p = run_pair(sc, m, n, tight(), true);
    describe(p.run, "unit");
    const SyncUnit* u = p.run.unit("unit");
    const SyncUnit* c = p.control.unit("unit");
    CHECK(u && u->applied && c);
    if (!u || !c) return;
    const double fixed = ms(n[late].dev + shift_at(*u, n[late].at()) - shift_at(*c, n[late].at() - frames(35.0)));
    // Design 7.4: case-T joins take no slack; a case-S join may move the
    // corrected piece by the reported eps, and only that piece.
    const UnitDiagnostics* d = p.run.diag_of("unit");
    CHECK(d != nullptr);
    double eps = 0.0;
    bool all_t = true;
    if (d) {
        for (const auto e : d->slack) eps = std::max(eps, std::fabs(ms(double(e))));
        for (const auto& j : d->joins) all_t = all_t && j.kase == JoinCase::transient;
    }
    std::printf("    the late note's residual %.2f ms; %zu joins; slack %.2f ms\n", fixed, u->joins.size(), eps);
    CHECK(std::fabs(fixed) <= 1.5 + (all_t ? 0.0 : eps));
    int moving = 0;
    for (const auto& sg : u->segments) moving += sg.offset != 0;
    CHECK(moving == 1);
    bool before = false, after = false;
    for (const auto& j : u->joins) {
        before = before || join_note(n, j) == late;
        after = after || join_note(n, j) == late + 1;
    }
    CHECK(before && after);
    CHECK(u->joins.size() == 2);
    double moved = 0.0;
    for (std::size_t i = 0; i < n.size(); ++i)
        if (i != late) moved = std::max(moved, std::fabs(ms(shift_at(*u, n[i].at()) - shift_at(*c, n[i].at()))));
    std::printf("    largest shift of another note against the control %.2f ms\n", moved);
    CHECK(moved <= 1.5);
}

}  // namespace

int main() {
    s6(Material::burst);
    s6(Material::bass);
    s6(Material::guitar);
    s6b();
    s6c();
    s7(true);
    s7(false);
    s8();
    s9();
    s10(Material::burst);
    s10(Material::bass);
    return finish("analyze_synctracks_fit");
}
