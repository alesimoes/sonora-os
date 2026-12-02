// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks, tempo, grid, key and reference (validation S22 to S29;
// design 5, M5 to M7).
#include <cmath>
#include <cstdio>

#include "sync_scenes.h"

using namespace sync_test;

namespace {

std::vector<float> kit_at(const std::vector<double>& beats, double seconds, bool sixteenth_hats, std::uint64_t seed) {
    auto x = silence(seconds);
    kit_signal(x, kit(beats, sixteenth_hats), seed);
    return x;
}

void s22() {
    std::printf("S22: kit alone, session tempo unset\n");
    const std::vector<double> bpms = quick() ? std::vector<double>{97.3, 120.0, 174.0} : std::vector<double>{63.0, 97.3, 120.0, 141.5, 174.0};
    for (double bpm : bpms) {
        const double sec = 20.0;
        Renderer r;
        r.add("kit", kit_at(constant_beats(bpm, sec), sec, false, 3));
        const Run run1 = run(r, tight());
        const double err = std::fabs(run1.report.bpm - bpm);
        std::printf("    %.1f bpm: reported %.3f (sigma %.4f), class %s, confidence %.2f, error %.3f\n", bpm,
                    run1.report.bpm, run1.diag.tempo.sigma_bpm, tempo_class_name(run1.diag.tempo.klass),
                    run1.report.bpm_confidence, err);
        CHECK(run1.ok && err <= 0.05);
        CHECK(run1.diag.tempo.klass == TempoClass::click);
        CHECK(run1.report.bpm_confidence >= 0.7);
    }
}

// S22b: a kit truly at 120 snaps to it; a session tempo the measurement
// rules out (120.2) is not reported.
void s22b() {
    std::printf("S22b: kit at 120 with jitter 3 ms, session tempo 120 then 120.2\n");
    const double sec = 20.0;
    Kit k = kit(constant_beats(120.0, sec), false);
    jitter(k.kick, 3.0, 9.0, 221);
    jitter(k.snare, 3.0, 9.0, 222);
    jitter(k.hat, 3.0, 9.0, 223);
    auto x = silence(sec);
    kit_signal(x, k, 224);
    for (double session : {120.0, 120.2}) {
        Renderer r;
        r.add("kit", x);
        SyncSettings s = tight();
        s.session_bpm = session;
        s.session_bpm_set = true;
        const Run run1 = run(r, s);
        std::printf("    session %.1f: reported %.4f (sigma %.4f), snapped %d, class %s\n", session, run1.report.bpm,
                    run1.diag.tempo.sigma_bpm, run1.diag.tempo.snapped, tempo_class_name(run1.diag.tempo.klass));
        CHECK(run1.ok && run1.diag.tempo.klass == TempoClass::click);
        if (session == 120.0) CHECK(run1.report.bpm == 120.0 && run1.diag.tempo.snapped);
        else CHECK(!run1.diag.tempo.snapped && std::fabs(run1.report.bpm - 120.0) <= 0.05);
    }
}

void s23() {
    std::printf("S23: octave, kit at 87 bpm with sixteenth hats\n");
    const double sec = 20.0;
    const auto x = kit_at(constant_beats(87.0, sec), sec, true, 4);
    struct Case {
        double session;
        bool set;
        double want;
    } cases[] = {{87.0, true, 87.0}, {174.0, true, 174.0}, {120.0, false, 0.0}};
    for (const Case& c : cases) {
        Renderer r;
        r.add("kit", x);
        SyncSettings s = tight();
        s.session_bpm = c.session;
        s.session_bpm_set = c.set;
        const Run run1 = run(r, s);
        std::printf("    session %s%.0f: reported %.2f bpm, other octaves seen:", c.set ? "" : "unset ", c.session, run1.report.bpm);
        for (double v : run1.diag.tempo.candidates) std::printf(" %.2f", v);
        std::printf("\n");
        const double b = run1.report.bpm;
        if (c.set) CHECK(std::fabs(b - c.want) <= 0.05);
        else CHECK(std::fabs(b - 87.0) <= 0.05 || std::fabs(b - 174.0) <= 0.05);
        CHECK(std::fabs(b - 130.5) > 1.0 && std::fabs(b - 58.0) > 1.0);
    }
}

void s24() {
    std::printf("S24: ensemble, kit 120, bass in half notes, guitar in dotted quarters\n");
    const Scene sc = make_scene();
    Notes bass_n;
    for (std::size_t i = 0; i < sc.beats.size(); i += 2) {
        Note n;
        n.time = sc.beats[i];
        n.pitch = int(i);
        bass_n.push_back(n);
    }
    Notes gtr;
    for (double t = sc.beats.front(); t < sc.beats.back(); t += 0.75 * kRate) {
        Note n;
        n.time = std::round(t);
        n.pitch = int(gtr.size());
        gtr.push_back(n);
    }
    Renderer r;
    r.add("kit", sc.ref);
    r.add("bass", render_notes(Material::bass, bass_n, sc.seconds, 241));
    r.add("guitar", render_notes(Material::guitar, gtr, sc.seconds, 242));
    const Run run1 = run(r, tight());
    std::printf("    fused %.2f bpm, agree %.2f, class %s\n", run1.report.bpm, run1.diag.tempo.agree,
                tempo_class_name(run1.diag.tempo.klass));
    CHECK(run1.ok && std::fabs(run1.report.bpm - 120.0) <= 0.05);
    CHECK(run1.diag.tempo.agree < 1.0 && run1.diag.tempo.agree > 0.5);
}

void s25() {
    std::printf("S25: drift, walk and step: never click; grid refused; track mode still syncs\n");
    const double sec = 24.0;
    Rng walk_rng(251);
    std::vector<double> walk_bpm{120.0};
    for (int k = 1; k < 64; ++k) walk_bpm.push_back(walk_bpm.back() * (1.0 + 0.004 * walk_rng.normal()));
    const std::function<double(int)> maps[] = {
        [](int k) { return 120.0 + 3.0 * double(k) / 48.0; },
        [&](int k) { return walk_bpm[std::size_t(std::min(k, 63))]; },
        [](int k) { return k < 16 ? 120.0 : 140.0; },
    };
    const char* names[] = {"drift 120 -> 123", "walk 0.4 %", "step 120 -> 140 @ bar 5"};
    for (int m = 0; m < 3; ++m) {
        const auto beats = beat_times(46, 0.5, maps[m]);
        const auto ref = kit_at(beats, sec, false, 5);
        {
            Renderer r;
            r.add("kit", ref);
            SyncSettings s = tight();
            s.reference = "grid";
            const Run g = run(r, s);
            std::printf("    %s: class %s, %.2f bpm; grid: %s\n", names[m], tempo_class_name(g.diag.tempo.klass), g.diag.tempo.bpm,
                        g.ok ? "accepted" : g.error.c_str());
            CHECK(g.diag.tempo.klass != TempoClass::click);
            CHECK(!g.ok && g.error.find("not played to a click") != std::string::npos);
        }
        Notes n = quarters(beats);
        jitter(n, 12.0, 40.0, 252);
        Run runs[2];
        for (int pass = 0; pass < 2; ++pass) {
            Renderer r;
            r.add("kit", ref);
            r.add("unit", render_notes(Material::bass, pass == 0 ? n : without_dev(n), sec, 253));
            runs[pass] = run(r, with_reference(r, "kit"));
        }
        const SyncUnit* u = runs[0].unit("unit");
        CHECK(u && u->applied);
        if (!u || !u->applied) continue;
        const Residuals res = residuals(n, *u, runs[1].unit("unit"), &n);
        print_residuals("bass", res);
        CHECK(res.median <= 4.0 && res.within8 >= 0.85);
    }
}

// A 12-bar kit at 120 played to a click by `human(sd_beat, 3 ms)`.
std::vector<float> human_kit(const Scene& sc, double sd_beat, Kit& k) {
    k = kit(sc.beats);
    human({&k.kick, &k.snare, &k.hat}, sc.beats, sd_beat, 3.0, 261);
    auto x = silence(sc.seconds);
    kit_signal(x, k, 1);
    return x;
}

// Validation S26 (54fa0e7e2): click class by accumulation; the unit moved;
// free notes against the fitted grid within 1.5 ms; the fitted grid within
// 3 sd_beat / sqrt(M) of the true click mid-song and twice that at the ends.
void s26() {
    std::printf("S26: grid mode, a kit played to a click, human(8 ms, 3 ms), 12 bars\n");
    const Scene sc = make_scene(120.0, 1, 24.0);
    Kit k;
    Renderer r;
    r.add("kit", human_kit(sc, 8.0, k));
    SyncSettings s = tight();
    s.reference = "grid";
    const Run run1 = run(r, s);
    const auto& te = run1.diag.tempo;
    std::printf("    class %s, s1 %.2f ms, wander %.2f ms\n", tempo_class_name(te.klass), ms(te.s1), ms(te.wander));
    CHECK(te.klass == TempoClass::click);
    describe(run1, "kit");
    const SyncUnit* u = run1.unit("kit");
    CHECK(run1.ok && u && u->applied);
    if (!u || !u->applied || run1.diag.targets.empty()) return;
    // Detector time base: the same kit without deviations, near the beats.
    const auto ctl = onsets_of(sc.ref);
    std::vector<double> bias;
    for (double b : sc.beats)
        for (const Onset& o : ctl)
            if (std::fabs(o.peak - b) < 0.02 * kRate) bias.push_back(o.peak - b);
    std::sort(bias.begin(), bias.end());
    const double det = bias.empty() ? 0.0 : bias[bias.size() / 2];
    const auto& tg = run1.diag.targets;
    const auto grid_at = [&](double t) {
        double best = 1e18;
        for (double x : tg)
            if (std::fabs(x - t) < std::fabs(best - t)) best = x;
        return best;
    };
    const double m = double(sc.beats.size());
    const double mid_bound = 3.0 * 8.0 / std::sqrt(m), end_bound = 2.0 * mid_bound;
    const double b_mid = sc.beats[sc.beats.size() / 2], b_first = sc.beats.front(), b_last = sc.beats[sc.beats.size() - 2];
    const double p_mid = ms(grid_at(b_mid + det) - b_mid - det), p_first = ms(grid_at(b_first + det) - b_first - det),
                 p_last = ms(grid_at(b_last + det) - b_last - det);
    std::printf("    fitted grid against the click: mid %+.2f ms (bound %.2f), ends %+.2f / %+.2f ms (bound %.2f)\n", p_mid,
                mid_bound, p_first, p_last, end_bound);
    CHECK(std::fabs(p_mid) <= mid_bound);
    CHECK(std::fabs(p_first) <= end_bound && std::fabs(p_last) <= end_bound);
    // Dense (validation section 1, 822db682f): every matched position (one
    // onset per metrical position) against the fitted grid.
    Notes all = k.kick;
    all.insert(all.end(), k.snare.begin(), k.snare.end());
    all.insert(all.end(), k.hat.begin(), k.hat.end());
    std::sort(all.begin(), all.end(), [](const Note& x, const Note& y) { return x.time < y.time; });
    Notes pos;
    for (const Note& x : all)
        if (pos.empty() || x.time != pos.back().time) pos.push_back(x);
    const UnitDiagnostics* d = run1.diag_of("kit");
    if (d) print_ownership("kit", d->onsets);
    std::vector<double> res;
    double sb = 0.0, sa = 0.0;
    for (const Note& x : pos)
        if (d && match_near(*d, x.at(), 0.015 * kRate)) {
            const double out = x.at() + double(shift_at(*u, x.at()));
            const double before = ms(x.at() - grid_at(x.at())), after = ms(out - grid_at(out));
            sb += before * before, sa += after * after;
            res.push_back(std::fabs(after));
        }
    std::vector<double> sorted(res);
    std::sort(sorted.begin(), sorted.end());
    const double med = sorted.empty() ? 0.0 : sorted[sorted.size() / 2];
    const double w = share_within(res, 7.2);
    std::printf("    matched positions %zu of %zu: median |r| against the fitted grid %.2f ms (bound 3), within 7.2 ms %.0f %%\n",
                res.size(), pos.size(), med, 100.0 * w);
    CHECK(res.size() * 20 >= pos.size() * 19);
    CHECK(!res.empty() && med <= 3.0 && w >= 0.9);
    // The test's own unweighted RMS against the grid (ruling 2026-12-01).
    std::printf("    RMS against the grid %.2f -> %.2f ms, ratio %.2f (bound 0.45); report dev %.2f -> %.2f ms\n",
                std::sqrt(sb / std::max<double>(1.0, double(res.size()))), std::sqrt(sa / std::max<double>(1.0, double(res.size()))),
                sb > 0.0 ? std::sqrt(sa / sb) : 0.0, d ? ms(d->stats.dev) : 0.0, d ? ms(d->dev_after) : 0.0);
    CHECK(sa <= 0.45 * 0.45 * sb);
}

// Validation S26b: human(15 ms, 3 ms) is still click; a 0.4 % walk with no
// other scatter is not.
void s26b() {
    std::printf("S26b: human(15 ms, 3 ms) is click; walk 0.4 %% is not\n");
    const Scene sc = make_scene(120.0, 1, 24.0);
    Kit k;
    Renderer r;
    r.add("kit", human_kit(sc, 15.0, k));
    SyncSettings s = tight();
    s.reference = "grid";
    const Run a = run(r, s);
    std::printf("    human 15: class %s, s1 %.2f ms, wander %.2f ms\n", tempo_class_name(a.diag.tempo.klass),
                ms(a.diag.tempo.s1), ms(a.diag.tempo.wander));
    CHECK(a.diag.tempo.klass == TempoClass::click);
    Rng walk_rng(262);
    std::vector<double> bpm{120.0};
    for (int i = 1; i < 64; ++i) bpm.push_back(bpm.back() * (1.0 + 0.004 * walk_rng.normal()));
    const auto beats = beat_times(46, 0.5, [&](int i) { return bpm[std::size_t(std::min(i, 63))]; });
    Renderer w;
    w.add("kit", kit_at(beats, 24.0, false, 5));
    const Run b = run(w, s);
    std::printf("    walk: class %s, s1 %.2f ms, wander %.2f ms\n", tempo_class_name(b.diag.tempo.klass), ms(b.diag.tempo.s1),
                ms(b.diag.tempo.wander));
    CHECK(b.diag.tempo.klass != TempoClass::click);
}

// The median off-beat position, in beats, of the notes as `u` plays them.
double off_beat_median(const Notes& n, const SyncUnit& u, const std::vector<double>& beats) {
    const double period = beats[1] - beats[0];
    std::vector<double> off;
    for (const Note& x : n) {
        const double out = x.at() + double(shift_at(u, x.at()));
        const double rel = (x.time - beats[0]) / period;
        if (rel - std::floor(rel + 1e-9) >= 0.1) off.push_back((out - (beats[0] + std::floor(rel + 1e-9) * period)) / period);
    }
    std::sort(off.begin(), off.end());
    return off.empty() ? 0.0 : off[off.size() / 2];
}

// Validation S27 (822db682f): dense. Track mode: all matched notes against
// the swung truth, human(8 ms, 2 ms), and nothing straightened. Grid mode
// warns, puts the on-beats on the grid and keeps the swing (off-beats are
// not targets).
void s27() {
    std::printf("S27: swing 0.62 on reference and unit, unit human(8 ms, 2 ms)\n");
    const Scene sc = make_scene();
    Kit k = kit(sc.beats);
    swing(k.hat, sc.beats, 0.62);
    auto ref = silence(sc.seconds);
    kit_signal(ref, k, 1);
    Notes n = eighths(sc.beats);
    swing(n, sc.beats, 0.62);
    levels(n, 6.0, 271);
    human({&n}, sc.beats, 8.0, 2.0, 272);
    Pair p;
    for (int pass = 0; pass < 2; ++pass) {
        Renderer r;
        r.add("kit", ref);
        r.add("unit", render_notes(Material::burst, pass == 0 ? n : without_dev(n), sc.seconds, 273));
        (pass == 0 ? p.run : p.control) = run(r, with_reference(r, "kit"));
    }
    describe(p.run, "unit");
    print_ownership("reference kit", onsets_of(ref));
    const SyncUnit* u = p.run.unit("unit");
    CHECK(u && u->applied);
    if (u && u->applied) {
        dense_bounds("swung unit", n, p, 2.0);
        const double sw = off_beat_median(n, *u, sc.beats);
        std::printf("    track mode: off-beat median position %.3f (want 0.62 +- 0.01)\n", sw);
        CHECK(std::fabs(sw - 0.62) <= 0.01);
    }
    Renderer r;
    r.add("kit", ref);
    r.add("unit", render_notes(Material::burst, n, sc.seconds, 273));
    SyncSettings s = tight();
    s.reference = "grid";
    const Run g = run(r, s);
    bool warned = false;
    for (const auto& x : g.report.units) warned = warned || x.reason.find("swing detected") != std::string::npos;
    std::printf("    grid mode: %s\n", g.ok ? (warned ? "swing warning shown" : "no warning") : g.error.c_str());
    CHECK(g.ok && warned);
    const SyncUnit* gu = g.unit("unit");
    if (!g.ok || !gu) return;
    const double period = sc.beats[1] - sc.beats[0];
    std::vector<double> on;
    for (const Note& x : n) {
        const double rel = (x.time - sc.beats[0]) / period;
        if (rel - std::floor(rel + 1e-9) < 0.1) on.push_back(ms(x.at() + double(shift_at(*gu, x.at())) - x.time));
    }
    const double on_ok = share_within(on, 4.8);
    const double off_med = off_beat_median(n, *gu, sc.beats);
    std::printf("    grid: on-beat notes within 4.8 ms %.0f %% of %zu (bound 90); off-beat median position %.3f\n",
                100.0 * on_ok, on.size(), off_med);
    CHECK(!on.empty() && on_ok >= 0.9);
    CHECK(std::fabs(off_med - 0.62) <= 0.01);
}

void s28() {
    std::printf("S28: key from the pitched unit, never from the drums\n");
    const Scene sc = make_scene();
    Notes n = at_fractions(sc.beats, {0.0});
    const int prog[] = {1, 3, 6, 1};  // A, D, E, A roots
    Notes chords;
    for (std::size_t i = 0; i < n.size(); i += 2) {
        Note c = n[i];
        c.pitch = prog[(i / 2) % 4];
        chords.push_back(c);
    }
    auto g = silence(sc.seconds);
    guitar(g, chords, false, 281, Chord::minor);
    Renderer r;
    r.add("kit", sc.ref);
    r.add("guitar", g);
    const Run run1 = run(r, with_reference(r, "kit"));
    std::printf("    with the guitar: \"%s\" (confidence %.2f)\n", run1.report.key.c_str(), run1.report.key_confidence);
    CHECK(run1.report.key == "A minor" || run1.report.key == "C major");
    Renderer only;
    only.add("kit", sc.ref);
    const Run run2 = run(only, tight());
    std::printf("    kit alone: \"%s\" (confidence %.2f)\n", run2.report.key.c_str(), run2.report.key_confidence);
    CHECK(run2.ok && run2.report.key.empty() && run2.report.key_confidence == 0.0);
}

void s29() {
    std::printf("S29: Auto reference\n");
    // Loose at 120 and, as its own check, at 80 bpm: the limit is a time.
    for (int loose = 0; loose < 3; ++loose) {
        const Scene sc = make_scene(loose == 2 ? 80.0 : 120.0);
        Renderer r;
        if (loose) {
            Kit k = kit(sc.beats);
            jitter(k.kick, 25.0, 60.0, 291);
            jitter(k.snare, 25.0, 60.0, 292);
            jitter(k.hat, 25.0, 60.0, 293);
            auto x = silence(sc.seconds);
            kit_signal(x, k, 1);
            r.add("kit", x);
        } else {
            r.add("kit", sc.ref);
        }
        Notes b = bassline(sc.beats, 29);
        jitter(b, loose ? 25.0 : 12.0, 60.0, 294);
        r.add("bass", render_notes(Material::bass, b, sc.seconds, 295));
        Notes gch = at_fractions(sc.beats, {0.0, 0.5});
        jitter(gch, loose ? 25.0 : 6.0, 60.0, 296);
        r.add("guitar", render_notes(Material::guitar, gch, sc.seconds, 297));
        auto shaker = silence(sc.seconds);
        burst(shaker, poisson(sc.seconds, 8.0, 298), 299);
        r.add("shaker", shaker);
        const Run run1 = run(r, tight());
        if (!loose) {
            const SyncUnit* k = run1.unit("kit");
            std::printf("    tight kit: reference is %s (tightness %.2f)\n",
                        run1.ok ? run1.report.units[run1.diag.reference].name.c_str() : run1.error.c_str(), run1.diag.reference_tightness);
            CHECK(run1.ok && k && k->reference);
        } else {
            std::printf("    all loose at %s bpm: %s\n", loose == 2 ? "80" : "120", run1.ok ? "a reference was chosen" : run1.error.c_str());
            if (run1.ok)
                std::printf("    chosen %s, tightness %.2f\n", run1.report.units[run1.diag.reference].name.c_str(), run1.diag.reference_tightness);
            for (const auto& u : run1.report.units) std::printf("    %s: %d onsets\n", u.name.c_str(), u.onsets);
            CHECK(!run1.ok && run1.error.find("no track is steady enough to follow") != std::string::npos);
        }
    }
}

}  // namespace

int main() {
    s22();
    s22b();
    s23();
    s24();
    s25();
    s26();
    s26b();
    s27();
    s28();
    s29();
    return finish("analyze_synctracks_tempo");
}
