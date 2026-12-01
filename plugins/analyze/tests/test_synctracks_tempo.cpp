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
        const Run run1 = run(r, SyncSettings{});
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
        SyncSettings s;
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
        SyncSettings s;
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
    const Run run1 = run(r, SyncSettings{});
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
            SyncSettings s;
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

void s26() {
    std::printf("S26: grid mode, click class, a kit with jitter 10 ms as the only unit\n");
    const Scene sc = make_scene();
    Kit k = kit(sc.beats);
    jitter(k.kick, 10.0, 30.0, 261);
    jitter(k.snare, 10.0, 30.0, 262);
    jitter(k.hat, 10.0, 30.0, 263);
    auto x = silence(sc.seconds);
    kit_signal(x, k, 1);
    Renderer r;
    r.add("kit", x);
    SyncSettings s;
    s.reference = "grid";
    const Run run1 = run(r, s);
    std::printf("    class %s, drift %.2f ms, sd %.2f ms\n", tempo_class_name(run1.diag.tempo.klass), ms(run1.diag.tempo.drift),
                ms(run1.diag.tempo.sd));
    describe(run1, "kit");
    const SyncUnit* u = run1.unit("kit");
    CHECK(run1.ok && u && u->applied);
    if (!u || !u->applied) return;
    // Detector time base: the same kit without jitter, its onsets near the beats.
    const auto ctl = onsets_of(sc.ref);
    std::vector<double> bias;
    for (double b : sc.beats)
        for (const Onset& o : ctl)
            if (std::fabs(o.peak - b) < 0.02 * kRate) bias.push_back(o.peak - b);
    std::sort(bias.begin(), bias.end());
    const double det = bias.empty() ? 0.0 : bias[bias.size() / 2];
    std::vector<double> ph;
    for (double b : sc.beats) {
        double best = 1e18;
        for (double t : run1.diag.targets)
            if (std::fabs(t - b - det) < std::fabs(best)) best = t - b - det;
        ph.push_back(best);
    }
    std::sort(ph.begin(), ph.end());
    const double phase = ms(ph[ph.size() / 2]);
    Notes all = k.kick;
    all.insert(all.end(), k.snare.begin(), k.snare.end());
    all.insert(all.end(), k.hat.begin(), k.hat.end());
    const Residuals res = residuals(all, *u, nullptr, nullptr);
    print_residuals("kit against the true grid", res);
    std::printf("    grid phase %+.2f ms from the truth\n", phase);
    CHECK(res.median <= 2.0);
    CHECK(std::fabs(phase) <= 1.5);
}

// Validation S27 (54fa0e7e2): track mode as S6 on free notes against the
// swung truth; grid mode warns, puts the on-beats on the grid and keeps the
// swing (off-beats are not targets).
void s27() {
    std::printf("S27: swing 0.62 on reference and unit, unit jitter 8 ms\n");
    const Scene sc = make_scene();
    Kit k = kit(sc.beats);
    swing(k.hat, sc.beats, 0.62);
    auto ref = silence(sc.seconds);
    kit_signal(ref, k, 1);
    Notes n = eighths(sc.beats);
    swing(n, sc.beats, 0.62);
    levels(n, 6.0, 271);
    jitter(n, 8.0, 30.0, 272);
    Pair p;
    for (int pass = 0; pass < 2; ++pass) {
        Renderer r;
        r.add("kit", ref);
        r.add("unit", render_notes(Material::burst, pass == 0 ? n : without_dev(n), sc.seconds, 273));
        (pass == 0 ? p.run : p.control) = run(r, with_reference(r, "kit"));
    }
    describe(p.run, "unit");
    const SyncUnit* u = p.run.unit("unit");
    CHECK(u && u->applied);
    const auto free = standalone(n, 0.75 * 0.5 * kRate);
    if (u && u->applied) {
        const TruthResiduals t = truth_residuals(n, p.run, p.control, free);
        std::printf("    free notes: used %zu, excluded %zu\n", t.used, t.excluded);
        print_residuals("swung unit, free notes", t.r);
        CHECK(t.excluded * 20 <= t.used + t.excluded);
        CHECK(t.r.median <= 1.5 && t.r.within3 >= 0.9);
    }
    Renderer r;
    r.add("kit", ref);
    r.add("unit", render_notes(Material::burst, n, sc.seconds, 273));
    SyncSettings s;
    s.reference = "grid";
    const Run g = run(r, s);
    bool warned = false;
    for (const auto& x : g.report.units) warned = warned || x.reason.find("swing detected") != std::string::npos;
    std::printf("    grid mode: %s\n", g.ok ? (warned ? "swing warning shown" : "no warning") : g.error.c_str());
    CHECK(g.ok && warned);
    const SyncUnit* gu = g.unit("unit");
    if (!g.ok || !gu) return;
    const double period = sc.beats[1] - sc.beats[0];
    std::size_t on = 0, on_ok = 0;
    std::vector<double> off;
    for (std::size_t i = 0; i < n.size(); ++i) {
        const double out = n[i].at() + double(shift_at(*gu, n[i].at()));
        const double rel = (n[i].time - sc.beats[0]) / period;
        const double beat = sc.beats[0] + std::floor(rel + 1e-9) * period;
        if (rel - std::floor(rel + 1e-9) < 0.1) {
            if (!free[i]) continue;
            ++on;
            on_ok += std::fabs(ms(out - n[i].time)) <= 3.0;
        } else {
            off.push_back((out - beat) / period);
        }
    }
    std::sort(off.begin(), off.end());
    const double off_med = off.empty() ? 0.0 : off[off.size() / 2];
    std::printf("    grid: on-beat free notes within 3 ms %zu of %zu; off-beat median position %.3f\n", on_ok, on, off_med);
    CHECK(on > 0 && double(on_ok) >= 0.9 * double(on));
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
    const Run run2 = run(only, SyncSettings{});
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
        const Run run1 = run(r, SyncSettings{});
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
    s27();
    s28();
    s29();
    return finish("analyze_synctracks_tempo");
}
