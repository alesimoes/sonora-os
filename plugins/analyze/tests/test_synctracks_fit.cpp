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

void s6(Material m) {
    std::printf("S6 %s: bassline, jitter 12 ms (cut at 40)\n", material_name(m));
    const Scene sc = make_scene();
    Notes n = m == Material::guitar ? at_fractions(sc.beats, {0.0}) : bassline(sc.beats, 6);
    if (m == Material::guitar) {  // two chords a bar
        Notes two;
        for (std::size_t i = 0; i < n.size(); i += 2) two.push_back(n[i]);
        n = two;
    }
    if (m == Material::burst) levels(n, 6.0, 62);
    jitter(n, 12.0, 40.0, 61);
    const bool rel = true;  // burst against the kit's kick is mixed material too: its control first
    const Pair p = run_pair(sc, m, n, SyncSettings{}, rel);
    describe(p.run, "unit");
    const SyncUnit* u = p.run.unit("unit");
    CHECK(p.run.ok && u && u->applied);
    if (!u || !u->applied) return;
    const Residuals r = residuals(n, *u, rel ? p.control.unit("unit") : nullptr, rel ? &n : nullptr);
    print_residuals(material_name(m), r);
    // Validation S6: burst holds 1.5 ms / 90 % within 3 ms, measured against
    // its control as well; only bass and guitar get 4 ms / 85 % within 8 ms.
    if (m == Material::burst) {
        CHECK(r.median <= 1.5);
        CHECK(r.within3 >= 0.9);
    } else if (rel) {
        CHECK(r.median <= 4.0);
        CHECK(r.within8 >= 0.85);
    } else {
        CHECK(r.median <= 1.5);
        CHECK(r.within3 >= 0.9);
    }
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

Notes s6_burst_notes(const Scene& sc, double bias_ms, double sd) {
    Notes n = bassline(sc.beats, 6);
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
    SyncSettings s;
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
        CHECK(d->dev_after <= 0.4 * d->stats.dev);
    } else {
        CHECK(std::fabs(med) <= 1.5);
    }
}

// Prints the piece holding `at` and its matches, for a note a check failed on.
void explain_piece(const Run& run, double at) {
    const UnitDiagnostics* d = run.diag_of("unit");
    if (!d || d->pieces.empty()) return;
    std::size_t k = 0;
    for (std::size_t j = 0; j < d->pieces.size(); ++j)
        if (d->pieces[j].start <= at) k = j;
    const auto& pc = d->pieces[k];
    std::printf("      piece %zu shift %+.2f:", k, ms(double(pc.shift)));
    for (std::size_t j = pc.m_lo; j < pc.m_hi; ++j)
        std::printf(" [%.3f s d%+.1f w%+.1f c%.2f]", d->matches[j].at / 48000.0, ms(d->matches[j].delta),
                    ms(d->matches[j].want), d->matches[j].conf);
    std::printf("\n");
}

void s8() {
    std::printf("S8: strength 0.5\n");
    const Scene sc = make_scene();
    const Notes n = s6_burst_notes(sc, 0.0, 12.0);
    SyncSettings s;
    s.strength = 0.5;
    const Pair p = run_pair(sc, Material::burst, n, s, false);
    describe(p.run, "unit");
    const SyncUnit* u = p.run.unit("unit");
    CHECK(u && u->applied);
    if (!u) return;
    const auto alone = standalone(n, kMinPiece);
    double worst = 0.0;
    for (std::size_t i = 0; i < n.size(); ++i)
        if (alone[i]) {
            const double err = std::fabs(ms(n[i].dev + shift_at(*u, n[i].at())) - 0.5 * ms(n[i].dev));
            if (err > 1.5)
                std::printf("    note %zu at %.3f s: deviation %+.2f ms, shift %+.2f ms\n", i, n[i].at() / 48000.0,
                            ms(n[i].dev), ms(double(shift_at(*u, n[i].at()))));
            if (err > 1.5) explain_piece(p.run, n[i].at());
            worst = std::max(worst, err);
        }
    std::printf("    worst |residual - deviation/2| %.2f ms\n", worst);
    CHECK(worst <= 1.5);
}

void s9() {
    std::printf("S9: tolerance 5 ms\n");
    const Scene sc = make_scene();
    const Notes n = s6_burst_notes(sc, 0.0, 12.0);
    SyncSettings s;
    s.tolerance_ms = 5.0;
    const Pair p = run_pair(sc, Material::burst, n, s, false);
    describe(p.run, "unit");
    const SyncUnit* u = p.run.unit("unit");
    const UnitDiagnostics* d = p.run.diag_of("unit");
    CHECK(u && u->applied && d);
    if (!u || !d) return;
    // A small deviation never gets a shift of its own: alone in its piece,
    // that piece does not move.
    for (const auto& pc : d->pieces)
        if (pc.m_hi - pc.m_lo == 1 && std::fabs(ms(d->matches[pc.m_lo].delta)) < 5.0) CHECK(pc.shift == 0);
    const auto alone = standalone(n, kMinPiece);
    double worst = 0.0;
    for (std::size_t i = 0; i < n.size(); ++i)
        if (alone[i] && std::fabs(ms(n[i].dev)) > 8.0) {
            const double err = std::fabs(ms(n[i].dev + shift_at(*u, n[i].at())));
            if (err > 1.5) {
                std::printf("    note %zu: deviation %+.2f ms, residual %+.2f ms\n", i, ms(n[i].dev), err);
                explain_piece(p.run, n[i].at());
            }
            worst = std::max(worst, err);
        }
    std::printf("    worst residual of notes over 8 ms: %.2f ms\n", worst);
    CHECK(worst <= 1.5);
}

void s10(Material m) {
    std::printf("S10 %s: one note 35 ms late among notes within 1 ms\n", material_name(m));
    const Scene sc = make_scene();
    Notes n = quarters(sc.beats);
    jitter(n, 0.4, 1.0, 101);
    const std::size_t late = 12;
    n[late].dev += frames(35.0);
    const Pair p = run_pair(sc, m, n, SyncSettings{}, true);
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
    s7(true);
    s7(false);
    s8();
    s9();
    s10(Material::burst);
    s10(Material::bass);
    return finish("analyze_synctracks_fit");
}
