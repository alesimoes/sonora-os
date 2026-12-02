// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks, offsets that hold (validation S1 to S5) and parts that
// must not be pulled to a wrong lag (S20a-d, S21; design 6.2, M8).
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "sync_scenes.h"

using namespace sync_test;

namespace {

std::vector<double> offsets_ms() {
    if (quick()) return {-40.0, -12.0, 3.0, 55.0};
    return {-55.0, -40.0, -12.0, -2.0, 3.0, 25.0, 55.0};
}

double worst_s1 = 0.0, worst_s2 = 0.0;

// Validation section 5, control table (design 4.2b, M12): the same true
// starts in every material; the onset position must not depend on it.
double median_offset(const std::vector<Onset>& on, const Notes& n) {
    std::vector<double> d;
    for (const Note& x : n) {
        double best = 1e18;
        for (const Onset& o : on)
            if (std::fabs(o.peak - x.at()) < std::fabs(best)) best = o.peak - x.at();
        if (std::fabs(best) < frames(20.0)) d.push_back(ms(best));
    }
    if (d.empty()) return 1e9;
    std::nth_element(d.begin(), d.begin() + std::ptrdiff_t(d.size() / 2), d.end());
    return d[d.size() / 2];
}

std::vector<Onset> picked(const std::vector<float>& x, int band) {
    std::vector<float> f, hi;
    onset_flux(x, kRate, nullptr, f, &hi);
    if (band == 0) return pick_onsets(f, kRate);   // full band, position and detection
    return pick_onsets(hi, kRate);                 // timing band alone
}

void control_table() {
    std::printf("Control table: onset position less the true start, median ms\n");
    const Scene sc = make_scene();
    const Notes n = eighths(sc.beats);
    const char* names[] = {"click", "burst", "kick", "snare", "hat", "bass"};
    std::vector<double> placed;
    for (int m = 0; m < 6; ++m) {
        auto x = silence(sc.seconds);
        Notes v = n;
        switch (m) {
        case 0: click(x, v); break;
        case 1: burst(x, v, 71); break;
        case 2: for (Note& k : v) k.tau = 0.12; burst(x, v, 72, true); break;
        case 3: for (Note& k : v) k.tau = 0.12; burst(x, v, 73); break;
        case 4: for (Note& k : v) k.tau = 0.03; burst(x, v, 74); break;
        default: bass(x, v, true, 75); break;
        }
        const double used = median_offset(onsets_of(x), n);
        std::printf("    %-6s detector %+6.2f   full band %+6.2f   timing band %+6.2f\n", names[m], used,
                    median_offset(picked(x, 0), n), median_offset(picked(x, 1), n));
        if (m < 5) placed.push_back(used);
    }
    const double spread = *std::max_element(placed.begin(), placed.end()) - *std::min_element(placed.begin(), placed.end());
    std::printf("    click to hat spread %.2f ms (bass printed, not asserted)\n", spread);
    CHECK(spread <= 1.5);
    // A held, saturated chord has no onset of its own (validation S12):
    // the detector must find the chord changes and nothing between them.
    const Notes ch = at_fractions(sc.beats, {0.0, 0.5}, 1);
    Notes two;
    for (std::size_t i = 0; i < ch.size(); i += 4) two.push_back(ch[i]);
    auto g = silence(sc.seconds);
    guitar(g, two, false, 76);
    const std::size_t found = count_strong(onsets_of(g), kStrongOnset);
    std::printf("    guitar: %zu strong onsets for %zu chords\n", found, two.size());
    std::vector<float> f;
    onset_flux(g, kRate, nullptr, f);
    std::vector<float> sorted(f);
    std::sort(sorted.begin(), sorted.end());
    const double med = sorted[sorted.size() / 2], p95 = sorted[sorted.size() * 95 / 100];
    const int hop = flux_params(kRate).hop, half = flux_params(kRate).window / 2;
    for (std::size_t c = 0; c < std::min<std::size_t>(4, two.size()); ++c) {
        const std::int64_t at = (std::int64_t(two[c].at()) - half) / hop;
        double peak = 0.0;
        for (std::int64_t k = at - 8; k <= at + 8; ++k)
            if (k >= 0 && k < std::int64_t(f.size())) peak = std::max(peak, double(f[std::size_t(k)]));
        std::printf("    guitar chord %zu: flux peak %.4f, median %.4f, p95 %.4f\n", c, peak, med, p95);
    }
    CHECK(found + 1 >= two.size() && found <= two.size() + 1);
}

void s1() {
    std::printf("S1: click eighths against a click reference\n");
    const Scene sc = make_scene();
    for (double off : offsets_ms()) {
        Notes ref = eighths(sc.beats), n = ref;
        offset(n, off);
        Renderer r;
        r.add("ref", render_notes(Material::click, ref, sc.seconds, 1));
        r.add("unit", render_notes(Material::click, n, sc.seconds, 1));
        const Run run1 = run(r, with_reference(r, "ref"));
        const SyncUnit* u = run1.unit("unit");
        CHECK(u && u->applied && u->segments.size() == 1 && u->joins.empty());
        if (!u || u->segments.empty()) continue;
        const double err = std::fabs(ms(double(u->segments[0].offset) + frames(off)));
        worst_s1 = std::max(worst_s1, err);
        std::printf("    offset %+6.1f ms: shift %+7.2f ms, error %.3f ms, confidence %.2f\n", off,
                    ms(double(u->segments[0].offset)), err, u->confidence);
        CHECK(err <= 0.5);
        CHECK(u->confidence >= 0.9);
    }
}

void s2() {
    std::printf("S2: burst sixteenths, noise at 30 dB SNR, levels varied, against the kit\n");
    const Scene sc = make_scene();
    for (double off : offsets_ms()) {
        Notes n = sixteenths(sc.beats);
        levels(n, 6.0, 22);
        offset(n, off);
        Renderer r;
        r.add("kit", sc.ref);
        auto x = render_notes(Material::burst, n, sc.seconds, 23);
        noise(x, 30.0, 24);
        r.add("unit", x);
        const Run run1 = run(r, with_reference(r, "kit"));
        const SyncUnit* u = run1.unit("unit");
        CHECK(u && u->applied && u->joins.empty());
        if (!u || u->segments.empty()) {
            describe(run1, "unit");
            continue;
        }
        const double err = std::fabs(ms(double(u->segments[0].offset) + frames(off)));
        worst_s2 = std::max(worst_s2, err);
        std::printf("    offset %+6.1f ms: shift %+7.2f ms, error %.3f ms\n", off, ms(double(u->segments[0].offset)), err);
        CHECK(err <= 1.0);
    }
}

void s3() {
    // Validation S3 (revised): 12 bars, three bars per offset.
    std::printf("S3: burst, 12 bars, piecewise +12 / -8 @ bar 4 / +20 @ bar 7 / 0 @ bar 10\n");
    const Scene sc = make_scene(120.0, 1, 25.0);
    const double bar = 4.0 * 0.5 * kRate;
    const auto truth = [&](double t) {
        const double b = (t - sc.beats.front()) / bar;  // bars from 0
        return b < 3.0 ? 12.0 : b < 6.0 ? -8.0 : b < 9.0 ? 20.0 : 0.0;
    };
    Notes n = sixteenths(sc.beats);
    levels(n, 6.0, 32);
    piecewise(n, [&](std::size_t, const Note& x) { return truth(x.time); });
    Renderer r;
    r.add("kit", sc.ref);
    r.add("unit", render_notes(Material::burst, n, sc.seconds, 33));
    const Run run1 = run(r, with_reference(r, "kit"));
    describe(run1, "unit");
    const SyncUnit* u = run1.unit("unit");
    CHECK(u && u->applied);
    if (!u) return;
    std::vector<std::size_t> changes;
    for (std::size_t i = 1; i < n.size(); ++i)
        if (n[i].dev != n[i - 1].dev) changes.push_back(i);
    std::size_t found = 0;
    for (const auto& j : u->joins) {
        const std::size_t k = join_note(n, j);
        found += std::find(changes.begin(), changes.end(), k) != changes.end();
    }
    const double precision = u->joins.empty() ? 0.0 : double(found) / double(u->joins.size());
    const double recall = double(found) / double(changes.size());
    std::printf("    %zu joins, cut precision %.2f, recall %.2f\n", u->joins.size(), precision, recall);
    CHECK(precision == 1.0 && recall == 1.0);
    for (std::size_t k = 0; k < u->segments.size(); ++k) {
        const double s = double(u->segments[k].start);
        std::size_t i = 0;
        while (i < n.size() && n[i].at() < s) ++i;
        if (i >= n.size()) continue;
        const double err = std::fabs(ms(double(u->segments[k].offset) + n[i].dev));
        std::printf("    piece %zu: shift %+7.2f ms, error %.3f ms\n", k, ms(double(u->segments[k].offset)), err);
        CHECK(err <= 1.0);
    }
}

void s4() {
    const int seeds = quick() ? 5 : 20;
    std::printf("S4: burst sixteenths, jitter 0.4 ms (cut at 1), seeds 1..%d\n", seeds);
    const Scene sc = make_scene();
    int applied = 0;
    for (int seed = 1; seed <= seeds; ++seed) {
        Notes n = sixteenths(sc.beats);
        levels(n, 6.0, std::uint64_t(seed) + 400);
        jitter(n, 0.4, 1.0, std::uint64_t(seed));
        Renderer r;
        r.add("kit", sc.ref);
        r.add("unit", render_notes(Material::burst, n, sc.seconds, std::uint64_t(seed) + 40));
        const Run run1 = run(r, with_reference(r, "kit"));
        const SyncUnit* u = run1.unit("unit");
        CHECK(u && !u->applied && u->reason.find("already in time") != std::string::npos);
        if (u && u->applied) ++applied;
        if (u && seed == 1) describe(run1, "unit");
    }
    std::printf("    false-correction rate %.2f\n", double(applied) / seeds);
}

void s5() {
    std::printf("S5: click eighths at +1 and -1 ms (inside the tolerance)\n");
    const Scene sc = make_scene();
    for (double off : {1.0, -1.0}) {
        Notes ref = eighths(sc.beats), n = ref;
        offset(n, off);
        Renderer r;
        r.add("ref", render_notes(Material::click, ref, sc.seconds, 1));
        r.add("unit", render_notes(Material::click, n, sc.seconds, 1));
        const Run run1 = run(r, with_reference(r, "ref"));
        describe(run1, "unit");
        const SyncUnit* u = run1.unit("unit");
        CHECK(u && !u->applied);
    }
}

double reason_ms(const SyncUnit& u) {
    double v = -1.0;
    return std::sscanf(u.reason.c_str(), "about %lf", &v) == 1 ? v : -1.0;
}

Run alias_run(const Scene& sc, const Notes& n, std::uint64_t seed) {
    Renderer r;
    r.add("kit", sc.ref);
    r.add("unit", render_notes(Material::burst, n, sc.seconds, seed));
    return run(r, with_reference(r, "kit"));
}

void print_lag(const Run& run1) {
    describe(run1, "unit");
    if (const UnitDiagnostics* d = run1.diag_of("unit"))
        std::printf("    coarse lag %+.2f ms (peak %.2f, factor %.2f%s), beyond %d at %+.2f ms\n", ms(d->lag.lag), d->lag.peak,
                    d->lag.conf_factor, d->lag.ambiguous ? ", ambiguous" : "", d->lag.beyond, ms(d->lag.beyond_lag));
}

// Design 6.2 "Which peak": unaccented sixteenths 85 ms late are the same
// signal as 40 ms early except at the ends; that is applied.
void s20a() {
    std::printf("S20a: unaccented burst sixteenths, offset +85 ms\n");
    const Scene sc = make_scene();
    Notes n = sixteenths(sc.beats);
    offset(n, 85.0);
    const Run run1 = alias_run(sc, n, 201);
    print_lag(run1);
    const SyncUnit* u = run1.unit("unit");
    const UnitDiagnostics* d = run1.diag_of("unit");
    CHECK(u && u->applied && !u->segments.empty());
    if (!u || u->segments.empty() || !d) return;
    const double err = std::fabs(ms(double(u->segments[0].offset)) - 40.0);
    std::printf("    shift %+.2f ms, error %.3f ms\n", ms(double(u->segments[0].offset)), err);
    CHECK(err <= 1.0);
    CHECK(d->lag.conf_factor == 1.0 && !d->lag.ambiguous);
}

// Accents make the true lag the strongest peak, outside the span: refused.
void s20b() {
    std::printf("S20b: accented burst bassline, offset +85 ms\n");
    const Scene sc = make_scene();
    Notes n = bassline(sc.beats, 202);
    levels(n, 6.0, 203);
    offset(n, 85.0);
    const Run run1 = alias_run(sc, n, 204);
    print_lag(run1);
    const SyncUnit* u = run1.unit("unit");
    CHECK(u && !u->applied && u->reason.find("off as a whole") != std::string::npos);
    CHECK(u && std::fabs(reason_ms(*u) - 85.0) <= 3.0);
}

// Two aliases about equally far, one early, one late: ambiguous, no move.
void s20c() {
    std::printf("S20c: unaccented burst thirty-seconds, offset +31 ms\n");
    const Scene sc = make_scene();
    Notes n = at_fractions(sc.beats, {0.0, 0.125, 0.25, 0.375, 0.5, 0.625, 0.75, 0.875}, 1);
    for (Note& x : n) x.tau = 0.02;
    offset(n, 31.0);
    const Run run1 = alias_run(sc, n, 205);
    print_lag(run1);
    const SyncUnit* u = run1.unit("unit");
    const UnitDiagnostics* d = run1.diag_of("unit");
    CHECK(u && d && d->lag.ambiguous);
    if (!u) return;
    double worst = 0.0;
    for (const auto& seg : u->segments) worst = std::max(worst, std::fabs(ms(double(seg.offset))));
    std::printf("    largest shift %.2f ms\n", worst);
    CHECK(!u->applied || worst <= 5.0);
}

// A jittered part has one broad, rippled peak: not ambiguous.
void s20d() {
    std::printf("S20d: S6 burst (jitter 12 ms): one broad peak\n");
    const Scene sc = make_scene();
    Notes n = bassline(sc.beats, 61);
    jitter(n, 12.0, 40.0, 62);
    const Run run1 = alias_run(sc, n, 63);
    print_lag(run1);
    const UnitDiagnostics* d = run1.diag_of("unit");
    CHECK(d && !d->lag.ambiguous && !d->lag.beyond);
}

// Validation S21 (822db682f, design 4.2c): the unit's onsets near a kit
// hit and far from every bass note are foreign; no bass note is; one piece.
void check_foreign(const Scene& sc, const Notes& n, const Run& run, bool assert_one_piece) {
    const UnitDiagnostics* d = run.diag_of("unit");
    const SyncUnit* u = run.unit("unit");
    CHECK(d && u);
    if (!d || !u) return;
    Notes hits = sc.kit.kick;
    hits.insert(hits.end(), sc.kit.snare.begin(), sc.kit.snare.end());
    hits.insert(hits.end(), sc.kit.hat.begin(), sc.kit.hat.end());
    const auto nearest = [](const Notes& v, double t) {
        double best = 1e18;
        for (const Note& x : v) best = std::min(best, std::fabs(x.at() - t));
        return best;
    };
    std::size_t bleed = 0, bleed_foreign = 0, notes = 0, notes_foreign = 0;
    double b_amp = 0.0, b_own = 0.0, n_amp = 0.0, n_own = 0.0;
    std::vector<double> amps;
    for (const Onset& o : d->onsets) amps.push_back(o.amp);
    std::sort(amps.begin(), amps.end());
    const double top = amps.empty() ? 1.0 : std::max(1e-12, double(amps[std::size_t(0.9 * double(amps.size() - 1))]));
    for (const Onset& o : d->onsets) {
        if (nearest(hits, o.peak) <= frames(3.0) && nearest(n, o.peak) > frames(100.0)) {
            ++bleed, bleed_foreign += o.foreign, b_amp += o.amp / top, b_own += o.own;
        } else if (nearest(n, o.peak) <= frames(15.0)) {
            ++notes, notes_foreign += o.foreign, n_amp += o.amp / top, n_own += o.own;
        }
    }
    std::printf("    bleed onsets %zu, foreign %zu (mean A/A_top %.3f, own %.2f); bass notes %zu, foreign %zu (A/A_top %.3f, own %.2f); %zu pieces\n",
                bleed, bleed_foreign, bleed ? b_amp / double(bleed) : 0.0, bleed ? b_own / double(bleed) : 0.0, notes,
                notes_foreign, notes ? n_amp / double(notes) : 0.0, notes ? n_own / double(notes) : 0.0, d->pieces.size());
    CHECK(bleed_foreign == bleed);
    CHECK(notes > 0 && notes_foreign == 0);
    if (assert_one_piece) CHECK(d->pieces.size() == 1 && u->joins.empty());
}

// Recovered shift relative to the control, with the kit bleeding in at
// `bleed_db` (0: none).
double s21_recovered(const Scene& sc, const Notes& n, double bleed_db) {
    Run runs[2];
    for (int pass = 0; pass < 2; ++pass) {
        auto x = render_notes(Material::bass, pass == 0 ? n : without_dev(n), sc.seconds, 211);
        if (bleed_db < 0.0) bleed(x, sc.ref, bleed_db, 0.0);
        Renderer r;
        r.add("kit", sc.ref);
        r.add("unit", x);
        runs[pass] = run(r, with_reference(r, "kit"));
    }
    describe(runs[0], "unit");
    const SyncUnit* u = runs[0].unit("unit");
    const SyncUnit* c = runs[1].unit("unit");
    CHECK(u && u->applied && c);
    if (!u || !c) return 0.0;
    if (const UnitDiagnostics* d = runs[0].diag_of("unit")) print_ownership("bass unit", d->onsets);
    if (bleed_db < 0.0) check_foreign(sc, n, runs[0], true);
    return ms(shift_at(*u, n[n.size() / 2].at()) - shift_at(*c, n[n.size() / 2].time));
}

void s21() {
    std::printf("S21: bass with the kit bleeding in at -25 dB, offset +20 ms\n");
    const Scene sc = make_scene();
    Notes n = quarters(sc.beats);
    offset(n, 20.0);
    const double got = s21_recovered(sc, n, -25.0);
    std::printf("    recovered %+.2f ms relative to the control (want -20)\n", got);
    CHECK(std::fabs(got + 20.0) <= 1.5);
    const double clean = s21_recovered(sc, n, 0.0);
    std::printf("    without the bleed: recovered %+.2f ms\n", clean);
    CHECK(std::fabs(clean + 20.0) <= 1.5);
    std::printf("S21b: the same with the bleed at -12 dB\n");
    const double loud = s21_recovered(sc, n, -12.0);
    std::printf("    recovered %+.2f ms relative to the control (want -20)\n", loud);
    CHECK(std::fabs(loud + 20.0) <= 1.5);
}

// Validation S21c: ghost notes 14 dB under the accents are the part's own
// notes (own near 1, level over 0.1 of the top): none is foreign.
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
    double own = 0.0;
    for (std::size_t i = 1; i < n.size(); i += 2) {
        const Onset* best = nullptr;
        for (const Onset& o : d->onsets)
            if (std::fabs(o.peak - n[i].at()) <= frames(15.0) && (!best || std::fabs(o.peak - n[i].at()) < std::fabs(best->peak - n[i].at())))
                best = &o;
        if (!best) continue;
        ++ghosts, ghosts_foreign += best->foreign, own += best->own;
        ghosts_matched += match_near(*d, n[i].at(), frames(15.0)) != nullptr;
    }
    std::printf("    ghost notes found %zu, foreign %zu, matched %zu, mean own %.2f; foreign onsets in the unit %zu\n", ghosts,
                ghosts_foreign, ghosts_matched, ghosts ? own / double(ghosts) : 0.0, d->foreign);
    // Printed, not asserted: a ghost the detector does not find is not a
    // 4.2c question (the count found is in the ADR-0353 amendments).
    CHECK(ghosts_foreign == 0);
    CHECK(ghosts_matched * 10 >= ghosts * 9);
}

}  // namespace

int main() {
    control_table();
    s1();
    s2();
    s3();
    s4();
    s5();
    s20a();
    s20b();
    s20c();
    s20d();
    s21();
    s21c();
    std::printf("worst shift error: S1 %.3f ms, S2 %.3f ms\n", worst_s1, worst_s2);
    return finish("analyze_synctracks_offsets");
}
