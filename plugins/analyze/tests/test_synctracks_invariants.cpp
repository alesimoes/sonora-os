// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks, the analysis-side invariants of design section 9 (M11;
// validation section 4): I1 exactness, I4 gate, I7 piece length, I8 span,
// I9 determinism, I10 improvement, I11 idempotence, and the report's
// round trip through the strict reader. I2 and I3 are in the groups and
// joins suites; I5, I6 and I12 are the planner's.
#include <cmath>
#include <cstdio>
#include <cstring>

#include "sync_scenes.h"

using namespace sync_test;

namespace {

struct Case {
    Material m;
    Notes notes;
    std::vector<float> x;
    Run run;
};

Case make_case(const Scene& sc, Material m) {
    Case c;
    c.m = m;
    c.notes = bassline(sc.beats, 6);
    if (m == Material::burst) levels(c.notes, 6.0, 62);
    jitter(c.notes, 12.0, 40.0, 61);
    c.x = render_notes(m, c.notes, sc.seconds, 5);
    Renderer r;
    r.add("kit", sc.ref);
    r.add("unit", c.x);
    c.run = run(r, with_reference(r, "kit"));
    return c;
}

void i1(const Case& c) {
    const SyncUnit* u = c.run.unit("unit");
    if (!u || !u->applied) { CHECK(false); return; }
    const auto y = virtual_apply(c.x, *u);
    std::size_t bad = 0, checked = 0;
    for (std::int64_t t = 0; t < std::int64_t(y.size()); ++t) {
        if (in_fade(*u, t)) continue;
        // the piece playing at t: the last join before t decides
        std::size_t k = 0;
        while (k < u->joins.size() && t >= u->joins[k].at) ++k;
        const float exact = float(sample(c.x, t - u->segments[k].offset));
        const float got = float(y[std::size_t(t)]);
        ++checked;
        bad += std::memcmp(&exact, &got, sizeof got) != 0;
    }
    std::printf("    I1 %s: %zu of %zu frames outside the fades differ from the shifted source\n", material_name(c.m), bad, checked);
    CHECK(bad == 0);
}

void i4_i7_i8_i10(const Case& c, double min_piece) {
    const SyncUnit* u = c.run.unit("unit");
    const UnitDiagnostics* d = c.run.diag_of("unit");
    if (!u || !d || !u->applied) { CHECK(false); return; }
    for (std::size_t k = 0; k < u->joins.size(); ++k) {
        // I4: under the gate (3 dB, 3x, kink 2.5), and on these synthetic
        // signals under 1.5 dB, 2x and kink 2.2, every join an S-curve.
        CHECK(u->joins[k].level_db <= 3.0 && u->joins[k].jump <= 3.0 && d->joins[k].kink <= 2.5);
        CHECK(u->joins[k].shape == SyncFade::s_curve);
        const JoinFigures f = measure(c.x, virtual_apply(c.x, *u), u->joins[k]);
        CHECK(f.level <= 1.5 && f.jump <= 2.0 && f.kink <= 2.2);
        CHECK(std::fabs(f.level - u->joins[k].level_db) <= 0.2);
        CHECK(std::fabs(f.jump - u->joins[k].jump) <= 0.1 * std::max(1.0, u->joins[k].jump));
    }
    for (std::size_t k = 2; k < d->pieces.size(); ++k) CHECK(d->pieces[k].start - d->pieces[k - 1].start >= min_piece);
    for (const auto& s : u->segments) CHECK(std::llabs(s.offset) <= std::int64_t(frames(60.0)));
    std::printf("    I10 %s: dev %.2f -> %.2f ms, %d skipped joins of %d wanted cuts\n", material_name(c.m), ms(d->stats.dev),
                ms(d->dev_after), d->skipped_joins, d->wanted_cuts);
    CHECK(d->dev_after < 0.8 * d->stats.dev);
}

void i9(const Scene& sc, const Case& c) {
    std::string a, b, err;
    CHECK(sync_report_to_json(c.run.report, a, err));
    Renderer r;
    r.add("kit", sc.ref);
    r.add("unit", c.x);
    const Run again = run(r, with_reference(r, "kit"));
    CHECK(sync_report_to_json(again.report, b, err));
    std::printf("    I9 %s: two runs give %s reports\n", material_name(c.m), a == b ? "identical" : "DIFFERENT");
    CHECK(a == b);
    SyncReport back;
    CHECK(parse_sync_report(a, back, err));
    CHECK(back.units.size() == c.run.report.units.size());
    CHECK(!parse_sync_report("{\"pass\":\"sync-tracks\",\"schema\":2}", back, err));
}

void i11(const Scene& sc, const Case& c, double max_ms) {
    const SyncUnit* u = c.run.unit("unit");
    if (!u || !u->applied) { CHECK(false); return; }
    Renderer r;
    r.add("kit", sc.ref);
    r.add("unit", to_float(virtual_apply(c.x, *u)));
    const Run again = run(r, with_reference(r, "kit"));
    const SyncUnit* v = again.unit("unit");
    CHECK(v != nullptr);
    if (!v) return;
    double worst = 0.0;
    for (const auto& s : v->segments) worst = std::max(worst, std::fabs(ms(double(s.offset))));
    const std::size_t cuts = v->joins.size();
    std::printf("    I11 %s: second run %s, %zu cuts (first run %zu), largest shift %.2f ms\n", material_name(c.m),
                v->applied ? "moves it" : v->reason.c_str(), cuts, u->joins.size(), worst);
    CHECK(double(cuts) <= 0.02 * double(u->joins.size()));
    CHECK(worst <= max_ms);
}

}  // namespace

int main() {
    const Scene sc = make_scene();
    for (Material m : {Material::burst, Material::bass}) {
        const Case c = make_case(sc, m);
        describe(c.run, "unit");
        i1(c);
        i4_i7_i8_i10(c, 0.75 * 0.5 * kRate);
        i9(sc, c);
        i11(sc, c, m == Material::burst ? 2.0 : 6.0);
    }
    return finish("analyze_synctracks_invariants");
}
