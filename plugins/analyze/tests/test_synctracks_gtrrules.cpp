// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks, guitars, revision 3: G14, the default result for a
// compressed guitar (brain/research/sync-tracks-guitar.md 00.4, 00.7): a
// phrase moved by one constant found by consensus, cuts only where a pick
// is clear, and nothing moved on a part already in time. Run at Tight
// (tight(): 1.5 ms, 100 %) like every scenario, so a 2 ms bound measures the
// rule and not the preset's strength.
#include <cstdio>
#include <cstdlib>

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

Run run_one(const Scene& sc, const std::vector<float>& x) {
    Renderer r;
    r.add("kit", sc.ref);
    r.add("unit", x);
    return run(r, with_reference(r, "kit"));
}

void phrases(const Run& run) {
    const UnitDiagnostics* d = run.diag_of("unit");
    if (!d) return;
    std::printf("      beating ignored %zu\n", d->guitar.beating_ignored);
    for (const GuitarPhrase& ph : d->guitar.phrases)
        std::printf("      phrase %d at %.3f s: l0 %+.2f ms%s, matched %zu, inliers %zu, c %+.2f ms, se %.2f ms, rhythm %s, %s%s%s\n",
                    ph.phrase, ph.start / kRate, ms(ph.l0), ph.l0_ok ? "" : " (refused)", ph.matched, ph.inliers, ms(ph.c),
                    ms(ph.se), ph.rhythm ? "yes" : "no", ph.cut ? "cuts" : ph.known ? "offset only" : "left",
                    ph.reason.empty() ? "" : ": ", ph.reason.c_str());
}

double signed_median(std::vector<double> v) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    return v[v.size() / 2];
}

// (a) the corrected riff, high gain.
Notes riff(const Scene& sc) { return repick_runs(at_fractions(sc.beats, {0.0, 0.5}, 1), 5); }
std::vector<float> riff_audio(const Scene& sc, const Notes& n, std::uint64_t seed) {
    return high(chords(n, true, 0.0, seed, true, 0.0), sc.seconds, seed);
}

// (b) held chords, one per two bars.
Notes held(const Scene& sc) { return every(at_fractions(sc.beats, {0.0}), 8); }
std::vector<float> held_audio(const Scene& sc, const Notes& n, std::uint64_t seed) {
    return high(chords(n, false, 20.0, seed), sc.seconds, seed);
}

// (c) two phrases of eighths, two beats of silence between them: the first
// phrase's last chord is stopped an eighth after it is picked.
struct TwoPhrases {
    Notes a, b;
};
TwoPhrases two_phrases(const Scene& sc) {
    TwoPhrases t;
    const Notes all = repick_runs(at_fractions(sc.beats, {0.0, 0.5}, 1), 7);
    const double mid = sc.beats[sc.beats.size() / 2];
    const double gap_end = sc.beats[std::min(sc.beats.size() - 1, sc.beats.size() / 2 + 2)];
    for (const Note& x : all) {
        if (x.time < mid) t.a.push_back(x);
        else if (x.time >= gap_end) t.b.push_back(x);
    }
    return t;
}
std::vector<float> two_audio(const Scene& sc, const TwoPhrases& t, std::uint64_t seed) {
    GtrPart p = chords(t.a, true, 0.0, seed, true, 0.0);
    const std::int64_t stop = std::int64_t(t.a.back().at() + frames(250.0));
    for (int st = 0; st < 6; ++st) {
        GtrEvent e;
        e.t = stop;
        e.string = st;
        e.kind = Ev::stop;
        p.ev.push_back(e);
    }
    const GtrPart q = chords(t.b, true, 0.0, seed + 1, true, 0.0);
    p.ev.insert(p.ev.end(), q.ev.begin(), q.ev.end());
    return high(p, sc.seconds, seed);
}

// Per note: the true deviation plus the applied shift, ms.
std::vector<double> ends(const Notes& n, const SyncUnit& u) {
    std::vector<double> r;
    for (const Note& x : n) r.push_back(ms(x.dev + shift_at(u, x.at())));
    return r;
}

void g14a() {
    std::printf("G14a: riff (corrected generator), high gain, offset +14 ms, jitter 4 ms\n");
    const Scene sc = make_scene();
    Notes n = riff(sc);
    offset(n, 14.0);
    jitter(n, 4.0, 12.0, 141);
    const Run run = run_one(sc, riff_audio(sc, n, 5));
    describe(run, "unit");
    phrases(run);
    const SyncUnit* u = run.unit("unit");
    CHECK(u != nullptr);
    if (!u) return;
    const std::vector<double> e = ends(n, *u);
    std::size_t worse = 0;
    for (std::size_t i = 0; i < n.size(); ++i) worse += std::fabs(e[i]) > std::fabs(ms(n[i].dev)) + 2.0;
    const double med = signed_median(e);
    std::printf("    median deviation ends %+.2f ms, notes more than 2 ms worse %zu of %zu, %zu segment(s)\n", med, worse, n.size(),
                u->segments.size());
    CHECK(u->applied && std::fabs(med) <= 2.0 && worse == 0);
}

void g14b() {
    std::printf("G14b: held chords, one per two bars, high gain, offset +14 ms\n");
    const Scene sc = make_scene();
    Notes n = held(sc);
    offset(n, 14.0);
    const Run run = run_one(sc, held_audio(sc, n, 21));
    describe(run, "unit");
    phrases(run);
    const SyncUnit* u = run.unit("unit");
    CHECK(u != nullptr);
    if (!u) return;
    CHECK(u->segments.size() <= 1 && u->joins.empty());  // no cut
    if (u->applied) {
        const double end = 14.0 + ms(double(u->segments.front().offset));
        std::printf("    moved as a whole: ends %+.2f ms\n", end);
        CHECK(std::fabs(end) <= 2.0);
    } else {
        // Left alone: the figure shown, when there is one, is the offset.
        double shown = 0.0;
        const auto at = u->reason.find("about ");
        if (at != std::string::npos) shown = std::atof(u->reason.c_str() + at + 6);
        std::printf("    left alone, figure shown %.0f ms\n", shown);
        if (at != std::string::npos) CHECK(std::fabs(shown - 14.0) <= 2.0);
    }
}

void g14c() {
    std::printf("G14c: two phrases two beats apart, +14 ms and -9 ms\n");
    const Scene sc = make_scene();
    TwoPhrases t = two_phrases(sc);
    offset(t.a, 14.0);
    offset(t.b, -9.0);
    const Run run = run_one(sc, two_audio(sc, t, 31));
    describe(run, "unit");
    phrases(run);
    const SyncUnit* u = run.unit("unit");
    CHECK(u != nullptr);
    if (!u) return;
    const double ma = signed_median(ends(t.a, *u)), mb = signed_median(ends(t.b, *u));
    const double gap_from = t.a.back().at() + frames(250.0), gap_to = t.b.front().at();
    bool in_gap = false;
    for (const SyncJoin& j : u->joins) in_gap = in_gap || (double(j.at) >= gap_from - frames(50.0) && double(j.at) < gap_to);
    std::printf("    phrase medians end %+.2f / %+.2f ms, %zu join(s), one in the gap: %s\n", ma, mb, u->joins.size(),
                in_gap ? "yes" : "no");
    CHECK(u->applied && std::fabs(ma) <= 2.0 && std::fabs(mb) <= 2.0 && in_gap);
}

void g14d() {
    std::printf("G14d: (a) to (c) in time, seeds 1 to 10: nothing moves\n");
    const Scene sc = make_scene();
    const TwoPhrases t = two_phrases(sc);
    std::size_t moved = 0;
    for (std::uint64_t seed = 1; seed <= 10; ++seed) {
        const std::vector<float> xs[3] = {riff_audio(sc, riff(sc), seed), held_audio(sc, held(sc), seed), two_audio(sc, t, seed)};
        for (int k = 0; k < 3; ++k) {
            const Run run = run_one(sc, xs[k]);
            const SyncUnit* u = run.unit("unit");
            const bool m = !u || u->applied;
            if (m) {
                std::printf("    seed %llu case %c moved\n", static_cast<unsigned long long>(seed), char('a' + k));
                describe(run, "unit");
                phrases(run);
            }
            moved += m;
        }
    }
    std::printf("    moved %zu of 30\n", moved);
    CHECK(moved == 0);
}

}  // namespace

int main() {
    g14a();
    g14b();
    g14c();
    g14d();
    return finish("poc_analyze_synctracks_gtrrules");
}
