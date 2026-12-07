// SPDX-License-Identifier: GPL-3.0-or-later
//
// Kit gestures (ADR-0353 "Kit gestures"): near-coincident hits of different
// drums move as one, anchored on the kick, joined before the earliest attack.
#include <cmath>
#include <cstdio>

#include "sync_kit.h"
#include "synctracks/phase2/kit_gesture.h"

using namespace sync_kit;

namespace {

constexpr int kStrokes = 12;
constexpr int kLate = 6;  // the stroke played 30 ms late

double stroke(int k) { return double(24000 * (k + 1)); }

// Kicks on a half-second pulse, each with a hat `gap_ms` after it, on their
// own mics; stroke kLate is 30 ms behind, kick and hat together.
struct Strokes {
    sync_synth::Notes kick, hat;
    std::vector<std::vector<float>> mics;
};

Strokes strokes(double gap_ms) {
    Strokes s;
    for (int k = 0; k < kStrokes; ++k) {
        sync_synth::Note n;
        n.time = stroke(k);
        n.dev = k == kLate ? frames(30.0) : 0.0;
        n.tau = 0.08;
        s.kick.push_back(n);
        n.time += frames(gap_ms);
        n.tau = 0.03;
        s.hat.push_back(n);
    }
    std::vector<float> kick = sync_synth::silence(stroke(kStrokes) / kRate + 1.0), hat = kick;
    sync_synth::burst(kick, s.kick, 3, true);
    sync_synth::burst(hat, s.hat, 4);
    s.mics = {std::move(kick), std::move(hat)};
    return s;
}

bool has_onset(const std::vector<Onset>& on, double t) {
    for (const Onset& o : on)
        if (std::fabs(o.peak - t) <= frames(5.0)) return true;
    return false;
}

// The stage with the truth's kicks, each tied to the onset standing for it.
void moves_together(double gap_ms) {
    std::printf("a kick %.0f ms before a hat moves with it, cut before the kick\n", gap_ms);
    const Strokes s = strokes(gap_ms);
    std::vector<Onset> pooled;
    CHECK(detect_onsets(s.mics, kRate, nullptr, pooled));
    KitStageSettings set;
    set.align = true;
    set.analyse = [&](const UnitSpec& kit, const Members&, const std::vector<Onset>& on, KitInput& in, std::string&) {
        in = KitInput{};
        in.confirmed = true;
        in.members_wanted = kit.track_ids;
        for (int k = 0; k < kStrokes; ++k)
            for (std::size_t i = 0; i < on.size(); ++i) {
                if (std::fabs(on[i].peak - s.kick[std::size_t(k)].at()) > frames(5.0)) continue;
                KitHit h;
                h.onset = i;
                h.at = on[i].peak;
                h.grid = on[i].peak - s.kick[std::size_t(k)].dev;
                h.spacing = 6000.0;
                h.window = 0;
                in.hits.push_back(h);
                break;
            }
        in.windows.push_back(KitWindow{frames(2.0), true});
        return true;
    };
    const UnitSpec kit{"kit", {1, 2}};
    std::vector<Target> targets;
    KitStageResult out;
    run_kit_stage(set, kRate, kit, 0, s.mics, pooled, targets, out);
    CHECK(out.ran);
    if (!out.ran) return;
    CHECK(out.input.hits.size() == std::size_t(kStrokes));
    CHECK(has_onset(out.input.onsets, s.kick[kLate].at()));
    CHECK(out.plan.figures.hits_moved == 1);
    CHECK(out.plan.joins.size() == 2);
    if (out.plan.joins.size() != 2) return;
    const SyncJoin& j = out.plan.joins.front().join;
    const double end = double(j.at - j.crossfade / 2 + j.crossfade);
    const double attack = s.kick[kLate].at() + double(std::min(j.left_offset, j.right_offset));
    std::printf("    join ends %.2f ms before the kick, fade %.2f ms, shift %+.2f ms\n", ms(attack - end),
                ms(double(j.crossfade)), ms(double(j.right_offset)));
    CHECK(end <= attack - frames(1.0));
    CHECK(j.crossfade >= std::int64_t(frames(5.0)));
    const double d = double(j.right_offset);
    CHECK(d < -frames(20.0));
    // The hat is dragged by the kick's shift: the played offset is kept.
    CHECK(shift_at(out.plan.pieces, s.hat[kLate].at()) == d);
}

// Onsets and hits by hand: (ms, role, ghost).
struct At {
    double ms;
    KitRole role;
    bool ghost;
};

KitInput hand(const std::vector<At>& at) {
    KitInput in;
    for (const At& a : at) {
        KitHit h;
        h.onset = in.onsets.size();
        h.role = a.role;
        h.ghost = a.ghost;
        h.at = 48000.0 + frames(a.ms);
        in.onsets.push_back(onset_at(h.at));
        in.hits.push_back(h);
    }
    return in;
}

void grouping() {
    std::printf("the 30 ms window and the anchor\n");
    const KitRole k = KitRole::kick, s = KitRole::snare;
    CHECK(kit_gestures(hand({{0, s, false}, {29, k, false}}), kRate).size() == 1);
    CHECK(kit_gestures(hand({{0, s, false}, {31, k, false}}), kRate).size() == 2);
    // Measured from the first attack, never chained.
    CHECK(kit_gestures(hand({{0, s, false}, {25, k, false}, {50, s, false}}), kRate).size() == 2);
    // Two hits of one drum are two strokes.
    CHECK(kit_gestures(hand({{0, k, false}, {20, k, false}}), kRate).size() == 2);
    const auto kick_wins = kit_gestures(hand({{0, s, false}, {10, k, false}}), kRate);
    CHECK(kick_wins.size() == 1 && kick_wins.front().anchor == 1);
    const auto ghost = kit_gestures(hand({{0, k, true}, {10, s, false}}), kRate);
    CHECK(ghost.size() == 1 && ghost.front().anchor == 1);
}

// A previous attack ending `gap_ms` before the gesture's earliest one.
void tight_gap(double gap_ms, bool made) {
    std::printf("%.1f ms between the previous attack and the gesture: %s\n", gap_ms, made ? "joined" : "skipped");
    KitInput in = hand({{0, KitRole::snare, false}, {500, KitRole::kick, false}, {510, KitRole::snare, false}});
    for (KitHit& h : in.hits) h.grid = h.at, h.spacing = 6000.0, h.window = 0;
    in.hits[1].grid -= frames(30.0);
    in.windows.push_back(KitWindow{frames(2.0), true});
    in.onsets[0].end = in.onsets[1].start - frames(gap_ms);
    in.gestures = kit_gestures(in, kRate);
    const Members quiet(2, std::vector<float>(96000, 0.0f));
    const KitPlan p = plan_kit(quiet, in, settings(KitPreset::minimal));
    if (made) {
        CHECK(p.figures.hits_moved == 1 && p.figures.skipped_joins == 0);
        CHECK(p.shift[1] != 0 && p.shift[2] == p.shift[1]);
    } else {
        CHECK(p.figures.hits_moved == 0 && p.figures.skipped_joins >= 1);
        CHECK(p.shift[1] == 0 && p.shift[2] == 0);
    }
}

}  // namespace

int main() {
    for (double gap : {3.0, 15.0, 29.0}) moves_together(gap);
    grouping();
    tight_gap(40.0, true);
    tight_gap(1.5, false);
    return finish("analyze_synctracks_kit_gesture");
}
