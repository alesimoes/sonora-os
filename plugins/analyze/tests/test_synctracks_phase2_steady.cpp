// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks Phase 2, a steady drummer (validation D1, D6; design 18.2,
// 18.3): one window however loose, ghost notes and between-beat kicks never
// beat evidence. 70 s songs: its own target, outside the 60 s suite budget.
#include "phase2_harness.h"

using namespace phase2_test;

namespace {

void d1() {
    for (double s_ms : {8.0, 15.0}) {
        std::printf("D1: steady 110.00 bpm, s %.0f ms\n", s_ms);
        const int seeds = sync_synth::quick() ? 5 : 20;
        int one = 0;
        for (int seed = 1; seed <= seeds; ++seed) {
            Song s = backbeat(steady_beats(110.0), 32);
            human(s, s_ms, 2.0, std::uint64_t(seed) * 101);
            const DrumAnalysis a = analyse_song(s, std::uint64_t(seed));
            int m = 0;
            for (const auto& b : a.beats) m += b.weight > 0.0;
            const double bound = 3.0 * s_ms / std::sqrt(double(std::max(1, m)));
            const int mid = a.grid.beats / 2;
            const double err = grid_error_ms(a, s, mid - 2, mid + 2);
            const bool single = a.windows.size() == 1;
            one += single;
            std::printf("    seed %2d: %zu window(s), s %.2f ms, M %d, mid-song grid error %.2f ms (bound %.2f)\n", seed,
                        a.windows.size(), 1000.0 * a.scatter / kRate, m, err, bound);
            if (!single) print_windows(a);
            CHECK(single);
            if (!a.windows.empty()) CHECK(std::fabs(a.windows.front().bpm - 110.0) <= 0.05);
            CHECK(err <= bound);
        }
        std::printf("    one window in %d of %d seeds\n", one, seeds);
    }
}

// Is a note at this time an on-beat one (its position a whole beat)?
bool on_beat_note(const Song& s, double t, double reach) {
    for (const DrumNote& n : s.notes)
        if ((n.drum == kKick || n.drum == kSnare) && std::fabs(n.time - t) <= reach)
            return std::fabs(n.pos - std::round(n.pos)) < 1e-9 && n.level > 0.25;
    return false;
}

void d6() {
    std::printf("D6: fills with ghost notes at bars 8, 16, 24; double kick in bars 20 to 23\n");
    Song s = backbeat(steady_beats(110.0), 32);
    for (int bar : {8, 16, 24}) fill(s, bar);
    double_kick(s, 20, 23);
    human(s, 8.0, 2.0, 606);
    const DrumAnalysis a = analyse(inputs_of(render_kit(s, 6, {kKick, kSnare, kTom1, kTom2})));
    print_windows(a);
    CHECK(a.windows.size() == 1);
    if (!a.windows.empty()) CHECK(std::fabs(a.windows.front().bpm - 110.0) <= 0.05);
    int used = 0, wrong = 0;
    for (const DrumHit& h : a.hits) {
        if (h.beat_used < 0) continue;
        ++used;
        if (h.ghost || !on_beat_note(s, h.t, 0.006 * kRate)) {
            ++wrong;
            std::printf("    y_k source at %.3f s (beat %d) is not an on-beat hit: ghost %d\n", h.t / kRate, h.beat_used,
                        int(h.ghost));
        }
    }
    std::printf("    %d y_k sources, %d not on a beat; ghosts %d, backbone %d\n", used, wrong, a.ghost_hits, a.backbone_hits);
    CHECK(used > 100);
    CHECK(wrong == 0);
    CHECK(a.ghost_hits >= 9);  // 4 ghost snares in each of the three fills
}

}  // namespace

int main() {
    d1();
    d6();
    return sync_test::finish("analyze_synctracks_phase2_steady");
}
