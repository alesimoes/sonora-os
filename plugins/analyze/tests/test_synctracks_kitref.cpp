// SPDX-License-Identifier: GPL-3.0-or-later
//
// A confirmed kit follows the reference the unconfirmed run finds
// (kit_view.h; the owner's session, 2026-12-02). There Sync Tracks with
// Align drums followed the kit at 107 bpm while the kit was only proposed,
// and stopped with "no track is steady enough to follow" once the same
// tracks were confirmed: the search read the confirmed kit's pooled onsets,
// overheads, hat and reverb included, instead of its mics.
//
// The scene: a kick mic on every beat, and two loose mics (hand percussion
// 40 to 55 ms either side of the beat, louder than the kick). Alone, the
// kick is the reference. Pooled, the loose hits outnumber the kick's and no
// test of steadiness passes, so the old search refused the confirmed kit.
#include <cmath>
#include <cstdio>
#include <string>

#include "sync_scenes.h"

using namespace sync_test;

namespace {

struct Mics {
    std::vector<float> kick, perc_a, perc_b;
};

// Each note 40 to 55 ms early or late, independently per mic.
Notes loose(const Notes& on_beat, std::uint64_t seed) {
    Notes n = on_beat;
    Rng g(seed);
    for (Note& x : n) {
        const double mag = 40.0 + 15.0 * g.uniform();
        x.dev = frames(g.uniform() < 0.5 ? -mag : mag);
        x.tau = 0.04;
        x.level = 1.5;
    }
    return n;
}

Mics make_mics(double seconds, const std::vector<double>& beats, std::uint64_t seed) {
    Mics m;
    Notes kick = quarters(beats);
    for (Note& x : kick) x.tau = 0.12;
    m.kick = silence(seconds);
    burst(m.kick, kick, seed, true);
    m.perc_a = silence(seconds);
    burst(m.perc_a, loose(quarters(beats), seed + 1), seed + 2);
    m.perc_b = silence(seconds);
    burst(m.perc_b, loose(quarters(beats), seed + 3), seed + 4);
    return m;
}

SyncSettings align_kit(const Renderer& r) {
    SyncSettings s;
    s.kit.align = true;
    for (const auto& u : r.specs())
        if (u.name == "kit") s.kit.kit_ids = u.track_ids;
    s.kit.track_names = {{s.kit.kit_ids.at(0), "Kick"}, {s.kit.kit_ids.at(1), "Perc A"}, {s.kit.kit_ids.at(2), "Perc B"}};
    return s;
}

std::size_t unit_index(const Run& run, const std::string& name) {
    for (std::size_t i = 0; i < run.report.units.size(); ++i)
        if (run.report.units[i].name == name) return i;
    return run.report.units.size();
}

// The regression: the unconfirmed run (each mic a unit) and the confirmed
// one (the kit one unit) find the same tempo, and the confirmed kit is the
// reference where the kick mic was.
void kit_follows_its_mics() {
    std::printf("kit ref: a confirmed kit follows the reference its mics give (kick tight, two loose mics)\n");
    const double seconds = 30.0;
    const std::vector<double> beats = constant_beats(120.0, seconds);
    const Mics m = make_mics(seconds, beats, 811);

    Renderer apart;
    apart.add("kick", m.kick);
    apart.add("perc a", m.perc_a);
    apart.add("perc b", m.perc_b);
    const Run control = run(apart, SyncSettings{});
    const SyncUnit* ck = control.unit("kick");
    std::printf("    unconfirmed: ok %d, bpm %.4f, live %d, reference %s\n", int(control.ok), control.report.bpm,
                int(control.diag.live), ck && ck->reference ? "kick" : "not the kick");
    CHECK(control.ok && ck && ck->reference);

    Renderer together;
    together.add("kit", std::vector<std::vector<float>>{m.kick, m.perc_a, m.perc_b});
    const Run kit = run(together, align_kit(together));
    const SyncUnit* k = kit.unit("kit");
    std::printf("    confirmed: ok %d, bpm %.4f, live %d, kit reference %d%s%s\n", int(kit.ok), kit.report.bpm,
                int(kit.diag.live), int(k && k->reference), kit.ok ? "" : ": ", kit.error.c_str());
    CHECK(kit.ok);
    CHECK(k && k->reference);
    CHECK(kit.ok && kit.diag.reference == unit_index(kit, "kit"));
    // The search read the same mics, so the same tempo, to the bit.
    CHECK(kit.ok && control.ok && kit.report.bpm == control.report.bpm);
    CHECK(kit.diag.live == control.diag.live);
}

// When even the kit's mics are not steady, the stop says what to do.
void loose_kit_says_what_to_do() {
    std::printf("kit ref: a kit of loose mics only\n");
    const double seconds = 30.0;
    const std::vector<double> beats = constant_beats(120.0, seconds);
    const Mics m = make_mics(seconds, beats, 821);
    Renderer together;
    together.add("kit", std::vector<std::vector<float>>{m.perc_a, m.perc_b});
    SyncSettings s;
    s.kit.align = true;
    for (const auto& u : together.specs()) s.kit.kit_ids = u.track_ids;
    const Run kit = run(together, s);
    std::printf("    %s\n", kit.ok ? "followed (a loose mic read steady enough)" : kit.error.c_str());
    // Only a refusal is checked: whether this scene's loose mics pass is the
    // steadiness tests' business, not this suite's.
    if (!kit.ok && kit.error.find("steady") != std::string::npos)
        CHECK(kit.error.find("choose a kit track as the reference") != std::string::npos);
}

}  // namespace

int main() {
    kit_follows_its_mics();
    loose_kit_says_what_to_do();
    return finish("analyze_synctracks_kitref");
}
