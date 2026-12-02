// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks, whose onset is it (validation S21, S21a to S21d; design
// 4.2c): bleed of the reference is an acoustic copy, a spike in the matched
// deltas; it is ignored, a part hidden behind it is picked again, a part
// locked to the reference is used as it is, and no played part is called
// a copy.
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "sync_scenes.h"

using namespace sync_test;

namespace {

Notes kit_hits(const Scene& sc) {
    Notes hits = sc.kit.kick;
    hits.insert(hits.end(), sc.kit.snare.begin(), sc.kit.snare.end());
    hits.insert(hits.end(), sc.kit.hat.begin(), sc.kit.hat.end());
    std::sort(hits.begin(), hits.end(), [](const Note& a, const Note& b) { return a.time < b.time; });
    Notes out;
    for (const Note& x : hits)
        if (out.empty() || x.time != out.back().time) out.push_back(x);
    return out;
}

double nearest(const Notes& v, double t) {
    double best = 1e18;
    for (const Note& x : v) best = std::min(best, std::fabs(x.at() - t));
    return best;
}

// Printed (S21: the designer's main unverified assumption, bleed timed
// within +-0.5 ms): the matched deltas in 0.5 ms bins around the spike.
void print_spike(const UnitDiagnostics& d) {
    const Spike& s = d.spike;
    std::printf("    spike %s: d_c %+.2f ms, n_c %zu beats (%zu matches), lambda %.2f, Q %.2e vs 0.001/W %.2e (W %d), "
                "quieter %d, runs %zu, nearly all %d, foreign %d\n",
                s.found ? "found" : "none", ms(s.d_c), s.n_c, s.members.size(), s.lambda, s.q,
                kSpikeAlpha / double(std::max(1, s.windows)), s.windows, int(s.quieter), s.runs, int(s.nearly_all),
                int(s.foreign));
    int bins[48] = {};
    for (double x : s.deltas) {
        const int b = int(std::floor((ms(x) - ms(s.d_c) + 12.0) / 0.5));
        if (b >= 0 && b < 48) ++bins[b];
    }
    std::printf("    deltas around d_c (0.5 ms bins, -12..+12 ms):");
    for (int b = 0; b < 48; ++b) std::printf(" %d", bins[b]);
    std::printf("\n");
}

// The unit's onsets near a kit hit and far from every bass note are
// foreign; no bass note is; one piece.
void check_foreign(const Scene& sc, const Notes& n, const Run& run) {
    const UnitDiagnostics* d = run.diag_of("unit");
    const SyncUnit* u = run.unit("unit");
    CHECK(d && u);
    if (!d || !u) return;
    const Notes hits = kit_hits(sc);
    std::size_t bleed = 0, bleed_foreign = 0, notes = 0, notes_foreign = 0;
    for (const Onset& o : d->onsets) {
        if (nearest(hits, o.peak) <= frames(3.0) && nearest(n, o.peak) > frames(100.0))
            ++bleed, bleed_foreign += o.foreign;
        else if (nearest(n, o.peak) <= frames(15.0))
            ++notes, notes_foreign += o.foreign;
    }
    std::printf("    bleed onsets %zu, foreign %zu; bass notes %zu, foreign %zu; %zu pieces\n", bleed, bleed_foreign, notes,
                notes_foreign, d->pieces.size());
    CHECK(bleed_foreign == bleed);
    CHECK(notes > 0 && notes_foreign == 0);
    CHECK(d->pieces.size() == 1 && u->joins.empty());
}

struct BassRuns {
    Run run, control;
};

BassRuns bass_runs(const Scene& sc, const Notes& n, double bleed_db) {
    BassRuns b;
    for (int pass = 0; pass < 2; ++pass) {
        auto x = render_notes(Material::bass, pass == 0 ? n : without_dev(n), sc.seconds, 211);
        if (bleed_db < 0.0) bleed(x, sc.ref, bleed_db, 0.0);
        Renderer r;
        r.add("kit", sc.ref);
        r.add("unit", x);
        (pass == 0 ? b.run : b.control) = run(r, with_reference(r, "kit"));
    }
    describe(b.run, "unit");
    return b;
}

double recovered(const BassRuns& b, const Notes& n) {
    const SyncUnit* u = b.run.unit("unit");
    const SyncUnit* c = b.control.unit("unit");
    CHECK(u && u->applied && c);
    if (!u || !c) return 0.0;
    return ms(shift_at(*u, n[n.size() / 2].at()) - shift_at(*c, n[n.size() / 2].time));
}

// One S21 run: the off-beat hats bleeding at -25 dB are a spike at 0 and
// foreign; no bass note is; one piece; +20 ms recovered within 1.5 ms.
void s21_case(double bpm, std::uint64_t seed, bool clean_too) {
    const Scene sc = make_scene(bpm, seed);
    Notes n = quarters(sc.beats);
    offset(n, 20.0);
    const BassRuns b = bass_runs(sc, n, -25.0);
    const UnitDiagnostics* d = b.run.diag_of("unit");
    CHECK(d != nullptr);
    if (!d) return;
    print_ownership("bass unit", d->onsets);
    print_spike(*d);
    // The margin is thin (Q(5, 0.24) = 5.7e-6 against 1.03e-5): fewer than
    // 5 hats in 5 distinct beats fails, and the fix is detecting more hats.
    CHECK(d->spike.found && std::fabs(ms(d->spike.d_c)) <= 0.5);
    check_foreign(sc, n, b.run);
    const double got = recovered(b, n);
    std::printf("    recovered %+.2f ms relative to the control (want -20)\n", got);
    CHECK(std::fabs(got + 20.0) <= 1.5);
    if (!clean_too) return;
    const double clean = recovered(bass_runs(sc, n, 0.0), n);
    std::printf("    without the bleed: recovered %+.2f ms\n", clean);
    CHECK(std::fabs(clean + 20.0) <= 1.5);
}

void s21() {
    std::printf("S21: bass with the kit bleeding in at -25 dB, offset +20 ms\n");
    s21_case(120.0, 1, true);
}

// S21e (8507ece2d): S21 over scene seeds 1..10 and at 100 and 140 bpm.
void s21e() {
    for (std::uint64_t seed = 1; seed <= 10; ++seed) {
        std::printf("S21e: seed %llu, 120 bpm\n", static_cast<unsigned long long>(seed));
        s21_case(120.0, seed, false);
    }
    std::printf("S21e: seed 1, 100 bpm\n");
    s21_case(100.0, 1, false);
}

// Proof of concept (ADR-0353 amendment, owner 2026-12-01): at 140 bpm the
// detector found no bleeding hat at all (0 bleed onsets, no spike, measured
// 2026-12-01), so the spike rule had nothing to see. Same bounds, run by
// poc_analyze_synctracks_foreign until hat detection at 140 bpm is fixed.
void s21e_140_poc() {
    std::printf("S21e (poc): seed 1, 140 bpm\n");
    s21_case(140.0, 1, false);
}

// The Poisson tail against the designer's table: the least n_c that is a
// spike for W = 97 (alpha 0.001).
void spike_table() {
    std::printf("Spike threshold: least n_c for W = 97\n");
    const double lambdas[] = {0.25, 0.5, 1.0, 1.7, 2.5, 4.0};
    // 8 at lambda 1.0, not the table's 9: Q(8, 1) = 1.025e-5 <= 0.001/97 =
    // 1.031e-5 (exact sum; recorded in the ADR-0353 amendments).
    const int want[] = {5, 7, 8, 11, 13, 16};
    for (int i = 0; i < 6; ++i) {
        int k = 0;
        while (poisson_tail(k, lambdas[i]) > kSpikeAlpha / 97.0) ++k;
        std::printf("    lambda %.2f: %d (want %d), Q %.2e\n", lambdas[i], k, want[i], poisson_tail(k, lambdas[i]));
        CHECK(k == want[i]);
    }
    CHECK(std::fabs(poisson_tail(1, 0.5) - (1.0 - std::exp(-0.5))) < 1e-12);
    CHECK(poisson_tail(0, 0.3) == 1.0);
}

// S21a: no false call. A played part makes no spike; S3's zero-scatter
// stretches may, and none is foreign (neither quieter nor interleaved).
const UnitDiagnostics* first_run(const Scene& sc, Material m, const Notes& n, Run& keep) {
    keep = run_pair(sc, m, n, tight(), false).run;
    return keep.diag_of("unit");
}

void s21a() {
    const int seeds = 20;
    std::printf("S21a: no spike on S6 burst, S6 bass, S6b over seeds 1..%d; S3's spikes not foreign\n", seeds);
    const Scene sc = make_scene();
    int spikes[3] = {0, 0, 0};
    for (int seed = 1; seed <= seeds; ++seed) {
        for (int k = 0; k < 3; ++k) {
            Notes n = k == 2 ? dense_bassline(sc.beats, 6) : quarters_syncopated(sc.beats);
            if (k != 1) levels(n, 6.0, 62);
            if (k == 2)
                human({&n}, sc.beats, 12.0, 3.0, std::uint64_t(seed), nullptr);
            else
                jitter(n, 12.0, 40.0, std::uint64_t(seed));
            Run r;
            const UnitDiagnostics* d = first_run(sc, k == 1 ? Material::bass : Material::burst, n, r);
            CHECK(d != nullptr);
            if (!d) continue;
            spikes[k] += d->spike.found;
            std::printf("    seed %2d %-8s: d_c %+.2f ms, n_c %zu, lambda %.2f, Q %.2e vs 0.001/W %.2e%s\n", seed,
                        k == 0 ? "S6 burst" : k == 1 ? "S6 bass" : "S6b", ms(d->spike.d_c), d->spike.n_c, d->spike.lambda,
                        d->spike.q, kSpikeAlpha / double(std::max(1, d->spike.windows)), d->spike.found ? "  SPIKE" : "");
        }
    }
    std::printf("    spikes: S6 burst %d, S6 bass %d, S6b %d of %d seeds each\n", spikes[0], spikes[1], spikes[2], seeds);
    CHECK(spikes[0] == 0 && spikes[1] == 0 && spikes[2] == 0);
    // S3's setting (test_synctracks_offsets.cpp): piecewise offsets, no scatter.
    const Scene s3 = make_scene(120.0, 1, 25.0);
    const double bar = 4.0 * 0.5 * kRate;
    Notes n = sixteenths(s3.beats);
    levels(n, 6.0, 32);
    piecewise(n, [&](std::size_t, const Note& x) {
        const double b = (x.time - s3.beats.front()) / bar;
        return b < 3.0 ? 12.0 : b < 6.0 ? -8.0 : b < 9.0 ? 20.0 : 0.0;
    });
    Renderer r;
    r.add("kit", s3.ref);
    r.add("unit", render_notes(Material::burst, n, s3.seconds, 33));
    const Run run1 = run(r, with_reference(r, "kit"));
    const UnitDiagnostics* d = run1.diag_of("unit");
    CHECK(d != nullptr);
    if (!d) return;
    std::printf("    S3:");
    print_spike(*d);
    CHECK(!d->spike.foreign);
}

void s21b() {
    std::printf("S21b: the same with the bleed at -12 dB\n");
    const Scene sc = make_scene();
    Notes n = quarters(sc.beats);
    offset(n, 20.0);
    const BassRuns b = bass_runs(sc, n, -12.0);
    const UnitDiagnostics* d = b.run.diag_of("unit");
    const SyncUnit* u = b.run.unit("unit");
    CHECK(d && u);
    if (!d || !u) return;
    print_ownership("bass unit", d->onsets);
    print_spike(*d);
    std::printf("    second pick %s: %zu matches, A over the spike's %.2f, median delta %+.2f ms\n",
                d->spike.second_pick ? "ran" : "did not run", d->spike.second_deltas.size(), d->spike.second_amp, d->spike.second_deltas.empty() ? 0.0 : [&] {
                    std::vector<double> v = d->spike.second_deltas;
                    std::nth_element(v.begin(), v.begin() + std::ptrdiff_t(v.size() / 2), v.end());
                    return ms(v[v.size() / 2]);
                }());
    CHECK(d->spike.found && d->spike.nearly_all && d->spike.second_pick);
    if (!d->spike.foreign) {
        std::printf("    the second pick did not find the bass notes; its deltas (ms):");
        for (double x : d->spike.second_deltas) std::printf(" %+.1f", ms(x));
        std::printf("\n");
    }
    CHECK(d->spike.foreign);
    // In no case cuts at kit hits or a shift under 15 ms.
    const Notes hits = kit_hits(sc);
    for (const Match& m : d->matches)
        if (std::fabs(m.delta - d->stats.bias) > frames(3.0))
            std::printf("    outlier match at %.3f s: delta %+.2f ms, hit %.2f ms away\n", m.at / kRate, ms(m.delta),
                        ms(nearest(hits, m.at)));
    if (u->applied) {
        for (const SyncSegment& s : u->segments) CHECK(std::fabs(ms(double(s.offset))) >= 15.0);
        for (const SyncJoin& j : u->joins) CHECK(nearest(hits, double(j.at)) > frames(3.0));
    }
    const double got = recovered(b, n);
    std::printf("    recovered %+.2f ms relative to the control (want -20)\n", got);
    CHECK(std::fabs(got + 20.0) <= 1.5);
}

// S21c: ghost notes 14 dB under the accents are the part's own notes (level
// over 0.1 of the top, no spike): none is foreign.
void s21c() {
    std::printf("S21c: burst with ghost notes 14 dB down, no bleed\n");
    const Scene sc = make_scene();
    Notes n = eighths(sc.beats);
    const double ghost = std::pow(10.0, -14.0 / 20.0);
    for (std::size_t i = 0; i < n.size(); ++i)
        if (i % 2 == 1) n[i].level *= ghost;
    Renderer r;
    r.add("kit", sc.ref);
    r.add("unit", render_notes(Material::burst, n, sc.seconds, 215));
    const Run run1 = run(r, with_reference(r, "kit"));
    const UnitDiagnostics* d = run1.diag_of("unit");
    CHECK(d != nullptr);
    if (!d) return;
    print_ownership("burst unit", d->onsets);
    std::size_t ghosts = 0, ghosts_foreign = 0, ghosts_matched = 0;
    for (std::size_t i = 1; i < n.size(); i += 2) {
        const Onset* best = nullptr;
        for (const Onset& o : d->onsets)
            if (std::fabs(o.peak - n[i].at()) <= frames(15.0) && (!best || std::fabs(o.peak - n[i].at()) < std::fabs(best->peak - n[i].at())))
                best = &o;
        if (!best) continue;
        ++ghosts, ghosts_foreign += best->foreign;
        ghosts_matched += match_near(*d, n[i].at(), frames(15.0)) != nullptr;
    }
    std::printf("    ghost notes found %zu, foreign %zu, matched %zu; foreign onsets in the unit %zu, spike %d\n", ghosts,
                ghosts_foreign, ghosts_matched, d->foreign, int(d->spike.found));
    CHECK(ghosts_foreign == 0);
    CHECK(ghosts_matched * 10 >= ghosts * 9);
}

// S21d: a locked part (a triggered sample: the kit's hits as `burst` at a
// fixed +7 ms) is used as it is: one piece, shift -7 ms within 0.5 ms.
void s21d() {
    std::printf("S21d: locked part, the kit's hits as burst at +7 ms\n");
    const Scene sc = make_scene();
    Notes n = kit_hits(sc);
    offset(n, 7.0);
    Renderer r;
    r.add("kit", sc.ref);
    r.add("unit", render_notes(Material::burst, n, sc.seconds, 217));
    const Run run1 = run(r, with_reference(r, "kit"));
    describe(run1, "unit");
    const UnitDiagnostics* d = run1.diag_of("unit");
    const SyncUnit* u = run1.unit("unit");
    CHECK(d && u);
    if (!d || !u) return;
    print_spike(*d);
    std::printf("    second pick %s, %zu matches; foreign onsets %zu; %s, %zu segments, shift %+.2f ms\n",
                d->spike.second_pick ? "ran" : "did not run", d->spike.second_deltas.size(), d->foreign,
                u->applied ? "applied" : u->reason.c_str(), u->segments.size(),
                u->segments.empty() ? 0.0 : ms(double(u->segments.front().offset)));
    CHECK(d->spike.found && d->spike.nearly_all && !d->spike.foreign);
    CHECK(d->foreign == 0);
    CHECK(u->applied && u->segments.size() == 1 && u->joins.empty());
    if (!u->segments.empty()) CHECK(std::fabs(ms(double(u->segments.front().offset)) + 7.0) <= 0.5);
}

}  // namespace

int main(int argc, char** argv) {
    if (poc_mode(argc, argv)) {
        s21e_140_poc();
        return finish("poc_analyze_synctracks_foreign");
    }
    spike_table();
    s21();
    s21e();
    s21a();
    s21b();
    s21c();
    s21d();
    return finish("analyze_synctracks_foreign");
}
