// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks Phase 2 through the pipeline (validation D12 to D14; design
// 18.5 to 18.7): the kit as one group with every join gated on every mic,
// a kit track left out, and the others following the moved heads. 70 s
// scenes, allowed by the validation outside the 60 s suite budget: their
// own target, labelled slow.
#include <cmath>
#include <cstdio>

#include "sync_kit.h"

using namespace sync_kit;

namespace {

const std::vector<std::size_t> kDisplaced = {5, 15, 25};  // kicks on beats 10, 30, 50
const std::vector<double> kDisplacedMs = {30.0, -30.0, 30.0};

struct Scene {
    Drummer d;
    std::vector<float> bass;
};

Scene make(std::uint64_t seed) {
    Scene s;
    s.d = drummer(deviations(8.0, 12.0, seed), kDisplaced, kDisplacedMs, seed);
    sync_synth::Notes notes = s.d.kit.kick;  // the bass sits on the kit's hits as played
    for (std::size_t i = 0; i < notes.size(); ++i) notes[i].pitch = int(i % 8), notes[i].level = 1.0;
    s.bass = sync_synth::silence(double(s.d.kick.size()) / kRate);
    sync_synth::bass(s.bass, notes, true, seed + 9);
    return s;
}

SyncSettings align(const Scene& s, Renderer& r, KitPreset preset, TruthAnalysis a) {
    SyncSettings set;
    set.kit.align = true;
    set.kit.preset = preset;
    for (const auto& u : r.specs())
        if (u.name == "kit") set.kit.kit_ids = u.track_ids;
    a.d = &s.d;
    set.kit.analyse = a;
    return set;
}

void add_kit(Renderer& r, const Scene& s) { r.add("kit", kit_mics(s.d)); }

// The kick's planned shift at the kit hit nearest `t` (frames).
std::int64_t kit_shift_near(const KitStageResult& k, double t) {
    std::size_t best = k.input.hits.size();
    double bd = 1e300;
    for (std::size_t i = 0; i < k.input.hits.size(); ++i)
        if (std::fabs(k.input.hits[i].at - t) < bd) bd = std::fabs(k.input.hits[i].at - t), best = i;
    return best < k.plan.shift.size() ? k.plan.shift[best] : 0;
}

// D12: one cut list for every mic; every join gated on every mic, the
// overhead's cymbal wash included; no kit onset sounds inside a fade (I3).
void d12() {
    std::printf("D12: mic-group coherence and the join gate on every kit mic (Minimal, D10's kit)\n");
    const Scene s = make(12);
    Renderer r;
    add_kit(r, s);
    const Run run1 = run(r, align(s, r, KitPreset::minimal, TruthAnalysis{}));
    CHECK(run1.ok);
    const SyncUnit* u = run1.unit("kit");
    CHECK(u != nullptr && run1.diag.kit.ran);
    if (!u || !run1.diag.kit.ran) return;
    describe(run1, "kit");
    const KitPlan& p = run1.diag.kit.plan;
    std::printf("    moved %d of %d, joins %d, skipped %d, worst %.2f dB / %.2fx / kink %.2f\n", p.figures.hits_moved,
                p.figures.hits_total, p.figures.joins, p.figures.skipped_joins, p.figures.worst_level_db,
                p.figures.worst_jump, p.figures.worst_kink);
    CHECK(u->applied && u->reference);
    CHECK(p.figures.hits_moved == 3);
    CHECK(u->segments.size() == u->joins.size() + 1);
    const auto mics = kit_mics(s.d);
    for (std::size_t m = 0; m < mics.size(); ++m) {
        const std::vector<double> y = virtual_apply(mics[m], *u);
        for (const SyncJoin& j : u->joins) {
            const JoinFigures f = measure(mics[m], y, j);
            if (!(f.level <= 3.0 && f.jump <= 3.0 && f.kink <= 2.2))
                std::printf("    mic %zu join at %.3f s: level %.2f dB, step %.2fx, kink %.2f\n", m, double(j.at) / kRate,
                            f.level, f.jump, f.kink);
            CHECK(f.level <= 3.0 && f.jump <= 3.0 && f.kink <= 2.2);
        }
    }
    for (const Onset& o : run1.diag.kit.input.onsets) {
        if (o.strength < kStrongOnset) continue;
        const double at = o.peak + double(shift_at(p.pieces, o.peak));
        CHECK(!in_fade(*u, std::int64_t(std::llround(at))));
    }
}

// D13: the kick's duplicate left out of the kit. The analysis links it, so
// the plan is not offered; unconfirmed, the kit is refused the same way.
void d13() {
    std::printf("D13: a kit track left out (the kick's duplicate), and an unconfirmed kit\n");
    const Scene s = make(13);
    for (int variant = 0; variant < 2; ++variant) {
        Renderer r;
        add_kit(r, s);
        r.add("kick copy", sync_synth::mic(s.d.kick, 0.0, -1.0, false));
        TruthAnalysis a;
        if (variant == 0) a.wanted = {std::uint64_t(std::stoull(r.id_of("kick copy")))};
        else a.confirmed = false;
        const Run run1 = run(r, align(s, r, KitPreset::minimal, a));
        CHECK(run1.ok);
        const SyncUnit* u = run1.unit("kit");
        CHECK(u != nullptr);
        if (!u) continue;
        std::printf("    %s: %s\n", variant == 0 ? "linked duplicate" : "unconfirmed", u->reason.c_str());
        CHECK(!run1.diag.kit.ran);
        CHECK(!u->applied);
        CHECK(u->reason.find(variant == 0 ? "same source" : "confirm") != std::string::npos);
    }
}

// D14: a bass on the kit's original hits follows the three moved kicks
// (within 1.5 ms of the kick's new position, relative to a control run
// with Phase 2 off); every other note keeps its control shift. Both units
// are in the one report, so one Compound and one undo step apply them.
void d14() {
    std::printf("D14: the others follow the moved heads (D10's kit and a bass on its hits)\n");
    const Scene s = make(14);
    Renderer r;
    add_kit(r, s);
    r.add("bass", s.bass);
    const Run control = run(r, SyncSettings{});
    const Run run1 = run(r, align(s, r, KitPreset::minimal, TruthAnalysis{}));
    CHECK(control.ok && run1.ok && run1.diag.kit.ran);
    const SyncUnit* b0 = control.unit("bass");
    const SyncUnit* b1 = run1.unit("bass");
    const SyncUnit* kit = run1.unit("kit");
    CHECK(b0 && b1 && kit);
    if (!b0 || !b1 || !kit || !run1.diag.kit.ran) return;
    describe(run1, "bass");
    CHECK(kit->applied && b1->applied);
    const double lat = frames(5.0);  // inside the note, past its attack
    for (std::size_t i = 0; i < s.d.kit.kick.size(); ++i) {
        const double t = s.d.kit.kick[i].at();
        const double rel = shift_at(*b1, t + lat) - shift_at(*b0, t + lat);
        const bool moved = std::find(kDisplaced.begin(), kDisplaced.end(), i) != kDisplaced.end();
        if (moved) {
            const double want = double(kit_shift_near(run1.diag.kit, t));
            std::printf("    kick %zu: kit %+.2f ms, bass %+.2f ms (relative to control)\n", i, ms(want), ms(rel));
            CHECK(std::fabs(ms(rel - want)) <= 1.5);
        } else {
            CHECK(rel == 0.0);
        }
    }
}

}  // namespace

int main() {
    d12();
    d13();
    d14();
    return finish("analyze_synctracks_kit_pipeline");
}
