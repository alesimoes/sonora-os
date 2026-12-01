// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks, offsets that hold (validation S1 to S5) and parts that
// must not be pulled to a wrong lag (S20, S21; design 6.2, M8).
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
    std::printf("S3: burst, piecewise +12 / -8 @ bar 5 / +20 @ bar 11 / 0 @ bar 14\n");
    const Scene sc = make_scene(120.0, 1, 30.0);
    const double bar = 4.0 * 0.5 * kRate;
    const auto truth = [&](double t) {
        const double b = (t - sc.beats.front()) / bar;  // bars from 0
        return b < 4.0 ? 12.0 : b < 10.0 ? -8.0 : b < 13.0 ? 20.0 : 0.0;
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

void s20() {
    // The beats are accented: unaccented sixteenths 85 ms late are the same
    // signal as sixteenths 40 ms early, except at the ends (see the report).
    std::printf("S20: burst sixteenths, accented beats, offset +85 ms (beyond the span)\n");
    const Scene sc = make_scene();
    Notes n = sixteenths(sc.beats);
    for (std::size_t i = 0; i < n.size(); ++i) n[i].level = i % 4 == 0 ? 1.0 : 0.5;
    offset(n, 85.0);
    Renderer r;
    r.add("kit", sc.ref);
    r.add("unit", render_notes(Material::burst, n, sc.seconds, 201));
    const Run run1 = run(r, with_reference(r, "kit"));
    describe(run1, "unit");
    const SyncUnit* u = run1.unit("unit");
    const UnitDiagnostics* d = run1.diag_of("unit");
    if (d) std::printf("    coarse lag %+.2f ms (peak %.2f), beyond %d at %+.2f ms\n", ms(d->lag.lag), d->lag.peak, d->lag.beyond, ms(d->lag.beyond_lag));
    CHECK(u && !u->applied);
    CHECK(u && (u->reason.find("off as a whole") != std::string::npos || u->reason.find("confidence") != std::string::npos));
}

void s21() {
    std::printf("S21: bass with the kit bleeding in at -25 dB, offset +20 ms\n");
    const Scene sc = make_scene();
    Notes n = quarters(sc.beats);
    offset(n, 20.0);
    Run runs[2];
    for (int pass = 0; pass < 2; ++pass) {
        auto x = render_notes(Material::bass, pass == 0 ? n : without_dev(n), sc.seconds, 211);
        bleed(x, sc.ref, -25.0, 0.0);
        Renderer r;
        r.add("kit", sc.ref);
        r.add("unit", x);
        runs[pass] = run(r, with_reference(r, "kit"));
    }
    describe(runs[0], "unit");
    const SyncUnit* u = runs[0].unit("unit");
    const SyncUnit* c = runs[1].unit("unit");
    CHECK(u && u->applied && c);
    if (!u || !c) return;
    const double got = ms(shift_at(*u, n[n.size() / 2].at()) - shift_at(*c, n[n.size() / 2].time));
    std::printf("    recovered %+.2f ms relative to the control (want -20)\n", got);
    CHECK(std::fabs(got + 20.0) <= 1.5);
}

}  // namespace

int main() {
    s1();
    s2();
    s3();
    s4();
    s5();
    s20();
    s21();
    std::printf("worst shift error: S1 %.3f ms, S2 %.3f ms\n", worst_s1, worst_s2);
    return finish("analyze_synctracks_offsets");
}
