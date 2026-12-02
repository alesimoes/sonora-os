// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks Phase 2, a drummer who changes tempo (validation D2 to D5,
// D7; design 18.3): windows where the playing asks for them, a continuous
// grid, a break kept whole. 70 s songs: own target, outside the 60 s budget.
#include "phase2_harness.h"

using namespace phase2_test;

namespace {

// bpm per beat index: `a` until bar `from`, a linear change to `b` by bar
// `to` (1-based, inclusive), `b` after.
std::function<double(int)> ramp(double a, double b, int from, int to) {
    return [=](int k) {
        const double k0 = (from - 1) * 4.0, k1 = to * 4.0;
        if (k < k0) return a;
        if (k >= k1) return b;
        return a + (b - a) * (k - k0) / (k1 - k0);
    };
}

DrumAnalysis song_with(const std::function<double(int)>& bpm, Song& s, std::uint64_t seed) {
    s = backbeat(curve_beats(32 * 4 + 1, bpm), 32);
    human(s, 8.0, 2.0, seed * 31);
    const DrumAnalysis a = analyse_song(s, seed);
    print_windows(a);
    return a;
}

void d2() {
    std::printf("D2: speeds up 3 %% linearly over bars 9 to 24, steady before and after\n");
    Song s;
    const DrumAnalysis a = song_with(ramp(110.0, 113.3, 9, 24), s, 2);
    const double err = grid_error_ms(a, s, 0, 32 * 4);
    std::printf("    %zu windows, worst true beat to grid %.2f ms\n", a.windows.size(), err);
    CHECK(a.windows.size() >= 5 && a.windows.size() <= 8);
    if (a.windows.size() >= 2) {
        CHECK(a.windows.front().bar_last >= 6 && a.windows.front().bar_last <= 10);
        CHECK(a.windows.back().bar_first >= 23 && a.windows.back().bar_first <= 27);
    }
    CHECK(err <= 15.0);
    CHECK(continuous(a));
}

void d3() {
    std::printf("D3: slows 2 %% linearly over bars 13 to 20\n");
    Song s;
    const DrumAnalysis a = song_with(ramp(110.0, 107.8, 13, 20), s, 3);
    const double err = grid_error_ms(a, s, 0, 32 * 4);
    int over = 0;
    for (const auto& w : a.windows) over += w.bar_last >= 13 && w.bar_first <= 20;
    std::printf("    %zu windows, %d over the ramp, worst %.2f ms\n", a.windows.size(), over, err);
    CHECK(over >= 2 && over <= 4);
    CHECK(err <= 15.0);
    CHECK(continuous(a));
}

void d4() {
    std::printf("D4: abrupt 110 to 116 bpm at bar 17\n");
    Song s;
    const DrumAnalysis a = song_with([](int k) { return k < 64 ? 110.0 : 116.0; }, s, 4);
    CHECK(a.windows.size() == 2);
    if (a.windows.size() == 2) {
        CHECK(std::abs(a.windows[1].bar_first - 17) <= 1);
        CHECK(std::fabs(a.windows[0].bpm - 110.0) <= 0.1);
        CHECK(std::fabs(a.windows[1].bpm - 116.0) <= 0.1);
    }
}

void d5() {
    std::printf("D5: 110 to 110.4 at bar 17 (too small to matter)\n");
    Song s;
    const DrumAnalysis a = song_with([](int k) { return k < 64 ? 110.0 : 110.4; }, s, 5);
    const double err = grid_error_ms(a, s, 0, 32 * 4);
    std::printf("    %zu window(s), worst %.2f ms\n", a.windows.size(), err);
    CHECK(a.windows.size() == 1 || a.windows.size() == 2);
    CHECK(err <= 10.0);
}

void d7() {
    std::printf("D7: a break, the kit silent in bars 13 to 16\n");
    Song s = backbeat(steady_beats(110.0), 32);
    kit_break(s, 13, 16);
    human(s, 8.0, 2.0, 707);
    const DrumAnalysis a = analyse_song(s, 7);
    print_windows(a);
    const double err = grid_error_ms(a, s, 64, 65);
    std::printf("    bar 17's downbeat to its grid beat: %.2f ms\n", err);
    CHECK(a.grid.beats > 64);
    CHECK(err <= 10.0);
    bool found = false;
    for (const auto& w : a.windows)
        if (w.bar_first <= 14 && w.bar_last >= 15) {
            found = true;
            CHECK(w.confidence < 0.5);
            CHECK(!w.usable);
        }
    CHECK(found);
}

}  // namespace

int main() {
    d2();
    d3();
    d4();
    d5();
    d7();
    return sync_test::finish("analyze_synctracks_phase2_tempo");
}
