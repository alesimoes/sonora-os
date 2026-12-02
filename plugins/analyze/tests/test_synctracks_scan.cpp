// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks v1 scan (design 6.8, I8; validation S20b2, S36 to S41): the
// reference is the kick/snare heads; only notes within +-scan_ms (50) of a
// head are paired, and a paired note off by more than the tolerance is
// aligned to it; the whole-track constant lag is found first, up to
// max_lag_ms (120). S20a and S20b are restated in test_synctracks_offsets.
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "sync_scenes.h"

using namespace sync_test;

namespace {

struct Two {
    Run run, control;
};

// A reference of in-time heads (burst on every note of `heads`) and the
// unit, with an optional control run of `control_notes` in its place.
Run run_on(const Notes& heads, const Notes& unit, double seconds, const SyncSettings& base, std::uint64_t seed) {
    Renderer r;
    r.add("ref", render_notes(Material::burst, heads, seconds, seed));
    r.add("unit", render_notes(Material::burst, unit, seconds, seed + 1));
    SyncSettings s = base;
    s.reference = r.id_of("ref");
    return run(r, s);
}

Two run_with_control(const Notes& heads, const Notes& unit, const Notes& control, double seconds, const SyncSettings& s,
                     std::uint64_t seed) {
    return {run_on(heads, unit, seconds, s, seed), run_on(heads, control, seconds, s, seed)};
}

// The residual of note i against its head, measured against the control
// (the same note rendered where `control` puts it), frames.
double residual(const Two& t, const Notes& n, const Notes& control, std::size_t i) {
    const SyncUnit* u = t.run.unit("unit");
    const SyncUnit* c = t.control.unit("unit");
    if (!u || !c) return 1e18;
    return (n[i].at() + shift_at(*u, n[i].at())) - (control[i].at() + shift_at(*c, control[i].at()));
}

bool cut_at(const Notes& n, const SyncUnit& u, std::size_t i) {
    for (const auto& j : u.joins)
        if (join_note(n, j) == i) return true;
    return false;
}

bool paired(const UnitDiagnostics& d, double at) {
    for (const Match& m : d.matches)
        if (std::fabs(m.at - at) < frames(10.0)) return true;
    return false;
}

// Paired with a reference head (6.8), as opposed to a sparse slot (6.2):
// 6.2's implied sixteenth slots between two heads are kept by 6.8 ("the
// only code change ... is w"), so an off-beat note can still be matched to
// the slot halfway between two beat heads. That match is not a scan
// pairing; with a reference of beat heads only, a head pairing has
// Match::head set and a sparse one never does.
bool paired_to_head(const UnitDiagnostics& d, double at) {
    for (const Match& m : d.matches)
        if (m.head && std::fabs(m.at - at) < frames(10.0)) return true;
    return false;
}

void s36() {
    std::printf("S36: burst quarters, notes at +35, -48, +3, +55, -70 ms among in-time notes\n");
    const Scene sc = make_scene();
    const Notes heads = quarters(sc.beats);
    Notes n = heads;
    const std::size_t idx[] = {6, 11, 16, 21, 26};
    const double off[] = {35.0, -48.0, 3.0, 55.0, -70.0};
    for (int k = 0; k < 5; ++k) n[idx[k]].dev = frames(off[k]);
    const Two t = run_with_control(heads, n, heads, sc.seconds, SyncSettings{}, 361);
    describe(t.run, "unit");
    const SyncUnit* u = t.run.unit("unit");
    const UnitDiagnostics* d = t.run.diag_of("unit");
    CHECK(u && u->applied && d);
    if (!u || !d) return;
    for (int k = 0; k < 2; ++k) {
        const double r = ms(residual(t, n, heads, idx[k]));
        std::printf("    note %+.0f ms: residual %+.2f ms, cut before %d\n", off[k], r, int(cut_at(n, *u, idx[k])));
        CHECK(std::fabs(r) <= 1.5);
        CHECK(cut_at(n, *u, idx[k]) && cut_at(n, *u, idx[k] + 1));
    }
    CHECK(shift_at(*u, n[idx[2]].at()) == 0.0);
    for (int k = 3; k < 5; ++k) {
        std::printf("    note %+.0f ms: shift %+.2f ms, paired %d\n", off[k], ms(shift_at(*u, n[idx[k]].at())),
                    int(paired(*d, n[idx[k]].at())));
        CHECK(!paired(*d, n[idx[k]].at()) && shift_at(*u, n[idx[k]].at()) == 0.0 && !cut_at(n, *u, idx[k]));
    }
    int moved = 0;
    for (std::size_t i = 0; i < n.size(); ++i)
        if (i != idx[0] && i != idx[1]) moved += shift_at(*u, n[i].at()) != 0.0;
    std::printf("    other notes moved: %d; heads with no note within 50 ms: %d\n", moved, d->heads_unscanned);
    CHECK(moved == 0);
    CHECK(d->heads_unscanned == 2);
}

void s37() {
    std::printf("S37: an off-beat note after a beat 20 ms late keeps its piece's shift\n");
    const Scene sc = make_scene();
    const Notes heads = quarters(sc.beats);
    Notes n = heads;
    const std::size_t k = 12;
    n[k].dev = frames(20.0);
    Note off = heads[k];
    off.time = std::round(0.5 * (sc.beats[k] + sc.beats[k + 1]));
    n.insert(n.begin() + std::ptrdiff_t(k + 1), off);
    const Run r = run_on(heads, n, sc.seconds, SyncSettings{}, 371);
    describe(r, "unit");
    const SyncUnit* u = r.unit("unit");
    const UnitDiagnostics* d = r.diag_of("unit");
    CHECK(u && d);
    if (!u || !d) return;
    const double beat = shift_at(*u, n[k].at()), note = shift_at(*u, n[k + 1].at());
    std::printf("    beat shift %+.2f ms, off-beat shift %+.2f ms, off-beat paired to a head %d (any match %d)\n", ms(beat),
                ms(note), int(paired_to_head(*d, n[k + 1].at())), int(paired(*d, n[k + 1].at())));
    CHECK(!paired_to_head(*d, n[k + 1].at()));
    CHECK(beat == note);
}

void s38() {
    std::printf("S38: latency +100 ms with 8 ms scatter (cut at 20)\n");
    const Scene sc = make_scene();
    const Notes heads = bassline(sc.beats, 381);
    Notes n = heads, control = heads;
    offset(control, 100.0);
    jitter(n, 8.0, 20.0, 382);
    offset(n, 100.0);
    const Two t = run_with_control(heads, n, control, sc.seconds, tight(), 383);
    describe(t.run, "unit");
    const SyncUnit* u = t.run.unit("unit");
    const UnitDiagnostics* d = t.run.diag_of("unit");
    CHECK(u && u->applied && d);
    if (!u || !d) return;
    // The lag is the track's constant, and with 8 ms of scatter over 30
    // notes the realised scatter's own centre is not 0 (its standard error
    // is 8 / sqrt(30) = 1.5 ms): the measured bias read +101.26 ms on
    // 2026-12-01. The constant to find is 100 ms plus that centre, the
    // median of the scatter actually drawn; 1.5 ms is the bound on it.
    std::vector<double> drawn;
    for (std::size_t i = 0; i < n.size(); ++i) drawn.push_back(ms(n[i].dev - control[i].dev));
    std::sort(drawn.begin(), drawn.end());
    const double centre = drawn[drawn.size() / 2];
    std::printf("    constant lag %+.2f ms (scatter's median %+.2f ms)\n", ms(d->lag.lag), centre);
    CHECK(std::fabs(ms(d->lag.lag) - (100.0 + centre)) <= 1.5);
    std::vector<double> r;
    for (std::size_t i = 0; i < n.size(); ++i) r.push_back(std::fabs(ms(residual(t, n, control, i))));
    std::vector<double> s = r;
    std::sort(s.begin(), s.end());
    const double median = s[s.size() / 2];
    const double within3 = share_within(r, 3.0);
    std::printf("    residual median %.2f ms, within 3 ms %.2f\n", median, within3);
    CHECK(median <= 1.5 && within3 >= 0.9);
    double worst = 0.0;
    for (const auto& seg : u->segments) worst = std::max(worst, std::fabs(double(seg.offset) + d->lag.lag));
    std::printf("    I8: largest |d_k + l0| %.2f ms\n", ms(worst));
    CHECK(worst <= frames(50.0) + 1.0);
}

double reason_ms(const SyncUnit& u) {
    double v = -1.0;
    return std::sscanf(u.reason.c_str(), "about %lf", &v) == 1 ? v : -1.0;
}

void s39() {
    std::printf("S39: accented bassline as a whole at 20, 60, 90, 120 ms; 130 refused\n");
    const Scene sc = make_scene();
    for (double off : {20.0, 60.0, 90.0, 120.0, 130.0}) {
        Notes n = bassline(sc.beats, 391);
        levels(n, 6.0, 392);
        offset(n, off);
        Renderer r;
        r.add("kit", sc.ref);
        r.add("unit", render_notes(Material::burst, n, sc.seconds, 393));
        SyncSettings s;
        s.reference = r.id_of("kit");
        const Run run1 = run(r, s);
        const SyncUnit* u = run1.unit("unit");
        CHECK(u != nullptr);
        if (!u) continue;
        if (off > 120.0) {
            std::printf("    +%.0f ms: %s\n", off, u->applied ? "applied" : u->reason.c_str());
            CHECK(!u->applied && u->reason.find("off as a whole") != std::string::npos);
            CHECK(std::fabs(reason_ms(*u) - off) <= 3.0);
            continue;
        }
        const double shift = u->segments.empty() ? 0.0 : ms(double(u->segments[0].offset));
        std::printf("    +%.0f ms: %s, %zu piece(s), shift %+.2f ms\n", off, u->applied ? "applied" : u->reason.c_str(),
                    u->segments.size(), shift);
        CHECK(u->applied && u->segments.size() == 1 && std::fabs(shift + off) <= 1.0);
    }
}

void s40() {
    std::printf("S40: a note 48 ms off among sixteenth heads: window 45 ms at 150 bpm, 50 at 110\n");
    for (double bpm : {150.0, 110.0}) {
        const Scene sc = make_scene(bpm);
        Notes heads = sixteenths(sc.beats);
        for (Note& x : heads) x.tau = 0.02;
        Notes n = heads;
        const std::size_t k = 4 * 10 + 2;
        n[k].dev = frames(48.0);
        const Run r = run_on(heads, n, sc.seconds, SyncSettings{}, 401);
        const SyncUnit* u = r.unit("unit");
        const UnitDiagnostics* d = r.diag_of("unit");
        CHECK(u && d);
        if (!u || !d) continue;
        double widest = 0.0;
        for (const Match& m : d->matches) widest = std::max(widest, m.window);
        const bool p = paired(*d, n[k].at());
        std::printf("    %.0f bpm: widest window %.2f ms, note paired %d, shift %+.2f ms\n", bpm, ms(widest), int(p),
                    ms(shift_at(*u, n[k].at())));
        if (bpm > 120.0) {
            // 0.45 of the reference's detected spacing: the detector places
            // heads within a few hundredths of a ms, so the spacing reads
            // 100.07 ms and the window 45.03 (2026-12-01). 0.25 ms covers
            // that; the point, a window under the 50 ms scan, stands.
            CHECK(widest <= frames(45.25));
            CHECK(!p && shift_at(*u, n[k].at()) == 0.0);
        } else {
            CHECK(p);
        }
    }
}

}  // namespace

int main() {
    s36();
    s37();
    s38();
    s39();
    s40();
    // S41: the S6, S10 and S11 suites (fit, joins) run with the new
    // defaults, scan_ms 50 and max_lag_ms 120, their assertions unchanged.
    std::printf("S41: S6, S10, S11 run under scan 50 / max lag 120 in their own suites\n");
    return finish("analyze_synctracks_scan");
}
