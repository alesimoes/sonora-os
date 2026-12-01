// SPDX-License-Identifier: GPL-3.0-or-later
//
// The default scene of validation section 5: 120 bpm, 4/4, 48 kHz, a
// `kit` reference with no deviation, and builders for the units played
// against it. Whole-frame truth throughout.
#pragma once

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

}  // namespace sync_test
