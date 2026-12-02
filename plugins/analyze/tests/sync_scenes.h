// SPDX-License-Identifier: GPL-3.0-or-later
//
// The default scene of validation section 5: 120 bpm, 4/4, 48 kHz, a
// `kit` reference with no deviation, and builders for the units played
// against it. Whole-frame truth throughout.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "sync_harness.h"
#include "sync_synth.h"

namespace sync_test {

using namespace sync_synth;

inline double scene_seconds() { return quick() ? 16.0 : 20.0; }

struct Scene {
    double seconds = 20.0;
    std::vector<double> beats;
    Kit kit;
    std::vector<float> ref;
};

inline Scene make_scene(double bpm = 120.0, std::uint64_t seed = 1, double seconds = 0.0) {
    Scene s;
    s.seconds = seconds > 0.0 ? seconds : scene_seconds();
    s.beats = constant_beats(bpm, s.seconds);
    s.kit = kit(s.beats);
    s.ref = silence(s.seconds);
    kit_signal(s.ref, s.kit, seed);
    return s;
}

enum class Material { click, burst, bass, guitar };

inline const char* material_name(Material m) {
    switch (m) {
    case Material::click: return "click";
    case Material::burst: return "burst";
    case Material::bass: return "bass";
    case Material::guitar: return "guitar";
    }
    return "?";
}

inline std::vector<float> render_notes(Material m, const Notes& n, double seconds, std::uint64_t seed, bool attack = true) {
    auto x = silence(seconds);
    switch (m) {
    case Material::click: click(x, n); break;
    case Material::burst: burst(x, n, seed); break;
    case Material::bass: bass(x, n, attack, seed); break;
    case Material::guitar: guitar(x, n, attack, seed); break;
    }
    return x;
}

inline Notes without_dev(Notes n) {
    for (Note& x : n) x.dev = 0.0;
    return n;
}

// Notes far enough from both neighbours to stand as a piece of their own
// (L_min = 0.75 beat): the qualifier of S6's cut count.
inline std::vector<bool> standalone(const Notes& n, double min_piece) {
    std::vector<bool> v(n.size(), false);
    for (std::size_t i = 1; i + 1 < n.size(); ++i)
        v[i] = n[i].at() - n[i - 1].at() >= min_piece && n[i + 1].at() - n[i].at() >= min_piece;
    return v;
}

// The scene's kit as reference plus one unit; runs it and, when `control`,
// the same unit without its deviations.
struct Pair {
    Run run, control;
};

inline Pair run_pair(const Scene& sc, Material m, const Notes& notes, SyncSettings base, bool with_control,
                     std::uint64_t seed = 5) {
    Pair p;
    for (int pass = 0; pass < (with_control ? 2 : 1); ++pass) {
        Renderer r;
        r.add("kit", sc.ref);
        r.add("unit", render_notes(m, pass == 0 ? notes : without_dev(notes), sc.seconds, seed));
        SyncSettings s = base;
        s.reference = r.id_of("kit");
        if (!s.keep_feel.empty()) s.keep_feel = {std::stoull(r.id_of("unit"))};
        (pass == 0 ? p.run : p.control) = run(r, s);
    }
    return p;
}

// Printed (validation S21): A_i / A_top and own_i of the foreign onsets and
// of the rest, over a unit's onsets as the pass found them.
inline void print_ownership(const char* what, const std::vector<Onset>& on) {
    std::vector<double> amps;
    for (const Onset& o : on) amps.push_back(o.amp);
    if (amps.empty()) return;
    std::sort(amps.begin(), amps.end());
    const double top = std::max(1e-12, amps[std::size_t(0.9 * double(amps.size() - 1))]);
    double fa = 0.0, fo = 0.0, ka = 0.0, ko = 0.0;
    std::size_t nf = 0, nk = 0;
    for (const Onset& o : on) {
        if (o.foreign) ++nf, fa += o.amp / top, fo += o.own;
        else ++nk, ka += o.amp / top, ko += o.own;
    }
    std::printf("    %s: %zu onsets, %zu foreign (mean A/A_top %.2f, own %.2f), kept: mean A/A_top %.2f, own %.2f\n", what,
                on.size(), nf, nf ? fa / double(nf) : 0.0, nf ? fo / double(nf) : 0.0, nk ? ka / double(nk) : 0.0,
                nk ? ko / double(nk) : 0.0);
}

// The share of |r| within `x` ms.
inline double share_within(const std::vector<double>& r, double x) {
    if (r.empty()) return 0.0;
    return double(std::count_if(r.begin(), r.end(), [&](double v) { return std::fabs(v) <= x; })) / double(r.size());
}

// Validation section 1, dense scenarios (822db682f): no note is free, the
// deviations are human(sd_beat, sd_note), and the bounds are on all matched
// notes: median |r| <= sd_note, 90 % within 2.4 sd_note, dev_after <= 0.45
// dev_before. Not a check on free notes: a dense part has none.
inline void dense_bounds(const char* what, const Notes& n, const Pair& p, double sd_note) {
    const TruthResiduals t = truth_residuals(n, p.run, p.control, std::vector<bool>(n.size(), true));
    const double w = share_within(t.r.per_note, 2.4 * sd_note);
    std::printf("    %s, all matched notes: used %zu, excluded %zu; median |r| %.2f ms (bound %.2f), within %.1f ms %.0f %% (bound 90)\n",
                what, t.used, t.excluded, t.r.median, sd_note, 2.4 * sd_note, 100.0 * w);
    for (const Note& x : n) {
        const bool in_run = p.run.diag_of("unit") && match_near(*p.run.diag_of("unit"), x.at(), 0.015 * kRate);
        const bool in_ctl = p.control.diag_of("unit") && match_near(*p.control.diag_of("unit"), x.time, 0.015 * kRate);
        if (!in_run || !in_ctl)
            std::printf("    excluded note at %.3f s, dev %+.2f ms: %s\n", x.time / kRate, ms(x.dev),
                        !in_run && !in_ctl ? "unmatched in both" : in_run ? "unmatched in the control" : "unmatched in the run");
    }
    CHECK(t.used > 0 && t.excluded * 20 <= t.used + t.excluded);
    CHECK(t.r.median <= sd_note);
    CHECK(w >= 0.9);
    const UnitDiagnostics* d = p.run.diag_of("unit");
    CHECK(d != nullptr);
    if (!d) return;
    const double ratio = d->stats.dev > 0.0 ? d->dev_after / d->stats.dev : 0.0;
    std::printf("    dev %.2f -> %.2f ms, ratio %.2f (bound 0.45)\n", ms(d->stats.dev), ms(d->dev_after), ratio);
    CHECK(d->dev_after <= 0.45 * d->stats.dev);
}

}  // namespace sync_test
