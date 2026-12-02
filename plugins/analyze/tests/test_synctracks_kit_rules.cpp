// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks Phase 2, the kit planner's rules on a known grid (validation
// D8 to D11; design 18.5, 18.6). No audio: the shifts, the reasons and
// the run-over outcomes; the joins are test_synctracks_kit_pipeline's.
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <iterator>

#include "sync_kit.h"
#include "synctracks/phase2/kit_check.h"
#include "synctracks/phase2/kit_rules.h"

using namespace sync_kit;

namespace {

// D10: three hits displaced by 30 ms; Minimal moves exactly those, to the
// edge of "in time", and nothing else.
void d10() {
    std::printf("D10: Minimal on a steady kit with three hits displaced by 30 ms\n");
    std::vector<double> dev = deviations(8.0, 12.0, 10);
    const int displaced[3] = {21, 62, 101};
    dev[21] = frames(30.0), dev[62] = frames(-30.0), dev[101] = frames(30.0);
    const KitInput in = backbeat(dev, 8.0);
    const KitPlan p = plan_kit_shifts(in, settings(KitPreset::minimal));
    int moved = 0;
    for (std::size_t i = 0; i < in.hits.size(); ++i) {
        const bool want = std::find(std::begin(displaced), std::end(displaced), int(i)) != std::end(displaced);
        if (p.shift[i] != 0) ++moved;
        if (want) {
            const double e = std::fabs(ms(final_error(in, p, i)));
            std::printf("    hit %zu: %+.2f ms -> %+.2f ms (%s)\n", i, ms(p.error[i]), ms(final_error(in, p, i)), kit_why_name(p.why[i]));
            CHECK(e >= 4.5 && e <= 5.5);
            CHECK(p.why[i] == KitWhy::far);
        } else {
            CHECK(p.shift[i] == 0);
        }
    }
    std::printf("    moved %d of %zu\n", moved, in.hits.size());
    CHECK(moved == 3);
    CHECK(double(moved) < 0.05 * double(in.hits.size()));
    CHECK(p.figures.hits_moved == 3 && p.figures.preset == "minimal");
}

// D11: Natural ends every hit beyond 5 ms at 20 % of its deviation, Tight
// on the grid; hits within 5 ms untouched by both.
void d11() {
    std::printf("D11: Natural and Tight on a steady kit (s 8 ms)\n");
    const std::vector<double> dev = deviations(8.0, 24.0, 11);
    const KitInput in = backbeat(dev, 8.0);
    for (KitPreset pr : {KitPreset::natural, KitPreset::tight}) {
        const KitPlan p = plan_kit_shifts(in, settings(pr));
        int moved = 0, dropped = 0;
        for (std::size_t i = 0; i < in.hits.size(); ++i) {
            const double e = p.error[i], f = final_error(in, p, i);
            if (std::fabs(ms(e)) <= 5.0) {
                CHECK(p.shift[i] == 0);
                continue;
            }
            // A move the plan check (18.5) dropped is reported, not applied.
            if (p.why[i] == KitWhy::dropped) {
                ++dropped;
                continue;
            }
            ++moved;
            if (pr == KitPreset::natural) CHECK(std::fabs(ms(f - 0.2 * e)) <= 1.0);
            else CHECK(std::fabs(ms(f)) <= 0.5);
        }
        std::printf("    %s: moved %d, dropped by the check %d\n", kit_preset_name(pr), moved, dropped);
        CHECK(moved > 0);
        CHECK(dropped <= 2);
    }
}

// D8 at the rules: a kick 45 ms early in bar 12, beat 3 (a rushed pair,
// landing on the previous kick's ring) is fixed by Minimal: the interval
// ends within 5.5 ms of the grid's.
void d8_rules() {
    std::printf("D8 (rules): a rushed kick 45 ms early at bar 12, beat 3\n");
    std::vector<double> dev = deviations(8.0, 12.0, 8);
    const std::size_t second = 11 * 4 + 2, first = second - 2;  // the kicks on beats 1 and 3
    dev[first] = 0.0;
    dev[second] = frames(-45.0);
    KitInput in = backbeat(dev, 8.0);
    KitRunOver r;
    r.first = first, r.second = second, r.kind = "rushed", r.on_body = true, r.bar = 12, r.beat = 3;
    // Design 18.6 defines a rushed pair as I < G - max(15 ms, 0.12 G). The
    // kicks on beats 1 and 3 at 110 bpm are G = 1090.9 ms apart, so rushed
    // needs the second over 130.9 ms early: 45 ms is not a rushed pair by
    // the formula (validation D8 calls it rushed; the formula is the
    // definition, ADR-0353 amendment 2026-12-01). D8's kick is a run-over
    // because it lands on the first kick's ring (on_body), which is how the
    // scene hands it in; the planner's resolution is what D8 measures.
    CHECK(!kit_rushed(in.hits[first].at, in.hits[second].at, in.hits[first].grid, in.hits[second].grid, kRate));
    CHECK(kit_rushed(in.hits[first].at, in.hits[first].at + (in.hits[second].grid - in.hits[first].grid) - frames(132.0),
                     in.hits[first].grid, in.hits[second].grid, kRate));
    in.runovers.push_back(r);
    const KitPlan p = plan_kit_shifts(in, settings(KitPreset::minimal));
    CHECK(p.runovers.size() == 1);
    if (p.runovers.size() != 1) return;
    const KitRunOverOutcome& o = p.runovers.front();
    std::printf("    interval %.1f ms -> %.1f ms (grid %.1f ms): %s\n", o.interval_ms, o.after_ms, o.grid_ms, o.outcome.c_str());
    CHECK(o.outcome == "fixed");
    CHECK(std::fabs(o.after_ms - o.grid_ms) <= 5.5);
    CHECK(p.shift[first] == 0 && p.shift[second] > 0);
    CHECK(p.figures.runovers_resolved == 1);
}

// D9: a kick 12 ms after another, its attack beginning within 6 ms of the
// first one's end: reported too close, neither moved, no cut between them,
// whatever the preset.
void d9() {
    std::printf("D9: a kick 12 ms after another (too close to separate)\n");
    for (KitPreset pr : {KitPreset::minimal, KitPreset::tight}) {
        std::vector<double> dev = deviations(8.0, 12.0, 9);
        dev[40] = 0.0;
        KitInput in = backbeat(dev, 8.0);
        const std::size_t second = add_kick_after(in, 40, 12.0, 8.0);
        KitRunOver r;
        r.first = 40, r.second = second, r.kind = "rushed", r.bar = 11, r.beat = 1;
        in.runovers.push_back(r);
        CHECK(kit_too_close(in, r, settings(pr)));
        const KitPlan p = plan_kit_shifts(in, settings(pr));
        CHECK(p.shift[40] == 0 && p.shift[second] == 0);
        CHECK(p.why[40] == KitWhy::too_close && p.why[second] == KitWhy::too_close);
        CHECK(p.runovers.size() == 1 && p.runovers.front().outcome == "too close");
        CHECK(p.figures.runovers_too_close == 1);
        for (const Piece& x : p.pieces) CHECK(x.onset != in.hits[second].onset);
        std::printf("    %s: %s\n", kit_preset_name(pr), p.runovers.empty() ? "?" : p.runovers.front().outcome.c_str());
    }
}

// 18.5's plan check: a move that brings two kicks closer, with one left out
// of tolerance, is dropped and reported.
void plan_check() {
    std::printf("18.5: the plan check drops a move that crowds the next kick\n");
    std::vector<double> dev(kBeats, 0.0);
    dev[50] = frames(-20.0);  // a kick 20 ms early: Minimal moves it 15 ms later
    dev[52] = frames(-14.0);  // the next kick, early but inside Minimal's rule
    KitInput in = backbeat(dev, 4.0);
    KitPlan p = plan_kit_shifts(in, settings(KitPreset::minimal));
    std::printf("    hit 50: %s, hit 52: %s\n", kit_why_name(p.why[50]), kit_why_name(p.why[52]));
    CHECK(p.why[50] == KitWhy::dropped && p.shift[50] == 0);
    CHECK(p.figures.dropped_by_check == 1);
}

// An unusable window (a break, confidence < 0.5) moves nothing (D7).
void unusable_window() {
    std::printf("D7 (rules): no hit in an unusable window moves\n");
    std::vector<double> dev(kBeats, 0.0);
    dev[10] = frames(30.0);
    KitInput in = backbeat(dev, 8.0);
    in.windows.front().usable = false;
    const KitPlan p = plan_kit_shifts(in, settings(KitPreset::tight));
    for (std::int64_t d : p.shift) CHECK(d == 0);
    CHECK(p.why[10] == KitWhy::unusable);
}

}  // namespace

int main() {
    d8_rules();
    d9();
    d10();
    d11();
    plan_check();
    unusable_window();
    return finish("analyze_synctracks_kit_rules");
}
