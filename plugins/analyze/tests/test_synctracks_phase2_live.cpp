// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks Phase 2, a live kit without a click (owner's session,
// 2026-12-02; ADR-0353 amendment "Window confidence on the beat evidence"):
// tempo drifting +-3 %, human scatter 12 ms, ghost snares, hats on eighths
// and 32nd-note double-kick runs. Every window must be usable and Tight
// must move the hits. Before the amendment the windows' concentration was
// taken on every backbone hit at four cycles per beat, where the runs'
// odd 32nds sit at phase pi and cancel the rest, and the rough pulse (a
// line through 16 beats) fell behind the drift until the runs' strokes
// became beat evidence and the beat count slipped. 70 s song: its own
// target, `slow`.
#include "phase2_harness.h"
#include "synctracks/onsets.h"
#include "synctracks/phase2/kit_input.h"
#include "synctracks/phase2/kit_plan.h"

using namespace phase2_test;
namespace st = sonora::analyze::synctracks;

namespace {

constexpr double kPiT = 3.14159265358979323846;

// A 32nd-note double-kick run over beats 3 and 4 of `bar` (1-based).
void kick_run(Song& s, int bar) {
    const double a = (bar - 1) * 4 + 2.0;
    for (int i = 0; i < 16; ++i) {
        if (i % 8 == 0) continue;  // the kick on 3 is there already
        s.notes.push_back({kKick, a + 0.125 * i, 0.0, i % 2 == 0 ? 0.9 : 0.8});
    }
}

Song live_song() {
    // One cycle of +-3 % around 108 bpm over the 32 bars (104.8 to 111.2).
    Song s = backbeat(curve_beats(32 * 4 + 1, [](int k) { return 108.0 * (1.0 + 0.03 * std::sin(2.0 * kPiT * k / 128.0)); }), 32);
    for (int bar = 1; bar <= 32; ++bar) {
        for (int b : {0, 2}) s.notes.push_back({kSnare, (bar - 1) * 4 + b + 0.75, 0.0, 0.2});  // ghosts, -14 dB
        if (bar % 2 == 0) kick_run(s, bar);
    }
    human(s, 12.0, 3.0, 2026);
    return s;
}

std::vector<st::Onset> onsets_of(const DrumAnalysis& a) {
    std::vector<st::Onset> on;
    for (const DrumHit& h : a.hits) {
        st::Onset o;
        o.peak = h.t;
        o.start = h.start;
        o.end = h.end;
        o.strength = 1.0f;
        o.transient = true;
        on.push_back(o);
    }
    return on;
}

void live_kit() {
    std::printf("live: 108 bpm +-3 %%, s 12 ms, ghosts, hats, 32nd double kick in every other bar\n");
    const Song s = live_song();
    const DrumAnalysis a = analyse(inputs_of(render_kit(s, 12, {kKick, kSnare, kHat})));
    print_windows(a);
    for (const auto& w : a.windows) {
        int ev = 0;
        double worst = 0.0, truth = 0.0;
        const double lag = detector_lag(a, s);
        for (int k = w.k_first; k < w.k_last && k < int(a.beats.size()); ++k) {
            truth = std::max(truth, std::fabs(a.grid.at(k) - lag - s.beats[std::size_t(k)]));
            if (a.beats[std::size_t(k)].weight <= 0.0) continue;
            ++ev;
            worst = std::max(worst, std::fabs(a.beats[std::size_t(k)].y - a.grid.at(k)));
        }
        std::printf("      bars %d-%d: %d of %d beats with evidence, worst |y - g| %.1f ms, worst |g - truth| %.1f ms\n",
                    w.bar_first, w.bar_last, ev, w.k_last - w.k_first, 1000.0 * worst / kRate, 1000.0 * truth / kRate);
    }
    int used_beats = 0, all_beats = 0;
    for (const auto& w : a.windows) {
        all_beats += w.k_last - w.k_first;
        if (w.usable) used_beats += w.k_last - w.k_first;
    }
    std::printf("    %d of %d beats in usable windows\n", used_beats, all_beats);
    CHECK(!a.windows.empty());
    CHECK(used_beats == all_beats);
    const double err = grid_error_ms(a, s, 0, 32 * 4);
    std::printf("    worst true beat to grid %.2f ms\n", err);
    CHECK(err <= 30.0);  // the tracker kept the beat count

    st::KitSettings set;
    set.rate = kRate;
    set.preset = st::KitPreset::tight;
    const st::KitInput in = st::kit_input_from(a, onsets_of(a), kRate);
    const st::KitPlan plan = st::plan_kit_shifts(in, set);
    int moved = 0, unusable = 0, why[9] = {0};
    for (std::size_t i = 0; i < plan.shift.size(); ++i) {
        moved += plan.shift[i] != 0;
        unusable += plan.why[i] == st::KitWhy::unusable;
        ++why[std::min(8, int(plan.why[i]))];
    }
    std::printf("    Tight: %d of %zu hits moved, %d in unusable windows\n", moved, plan.shift.size(), unusable);
    for (int w = 0; w < 9; ++w)
        if (why[w]) std::printf("      %s: %d\n", st::kit_why_name(st::KitWhy(w)), why[w]);
    // Only the hits past the grid's ends (a few before bar 1 and after the
    // last beat) are outside every window; a third or more of the backbone
    // is beyond Tight's 5 ms at 12 ms scatter, and those move.
    const int all = int(plan.shift.size());
    CHECK(20 * unusable <= all);
    CHECK(3 * moved >= all);
}

}  // namespace

int main() {
    live_kit();
    return sync_test::finish("analyze_synctracks_phase2_live");
}
