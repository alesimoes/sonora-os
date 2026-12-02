// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks Phase 2, the proposed tempo map (design 18.4): it always starts
// at frame 0 (the format's rule, which the report validator enforces), and
// the beats it gives stay on the detected grid. Regression: a first window
// starting after frame 0 (a count-in) made the whole report invalid
// ("the proposed tempo map does not start at frame 0") and nothing applied.
#include <cmath>
#include <cstdio>

#include "sonora/analyze/sync_tracks_report.h"
#include "synctracks/phase2/phase2_fill.h"
#include "sync_harness.h"

using namespace sonora::analyze::synctracks::phase2;
using sync_test::g_failures;

namespace {

constexpr double kRateHz = 48000.0;

// Two windows of four bars: 120 then 126 bpm, the first starting at `t0`.
DrumAnalysis analysis_from(double t0) {
    DrumAnalysis a;
    a.ran = true;
    a.rate = kRateHz;
    const double p1 = 60.0 * kRateHz / 120.0, p2 = 60.0 * kRateHz / 126.0;
    a.grid.knot_k = {0, 16, 32};
    a.grid.knot_t = {t0, t0 + 16 * p1, t0 + 16 * p1 + 16 * p2};
    a.grid.beats = 33;
    TempoWindow w1, w2;
    w1.bar_first = 1, w1.bar_last = 4, w1.k_first = 0, w1.k_last = 16;
    w1.from_frame = a.grid.knot_t[0], w1.to_frame = a.grid.knot_t[1], w1.bpm = 120.0, w1.period = p1;
    w2.bar_first = 5, w2.bar_last = 8, w2.k_first = 16, w2.k_last = 32;
    w2.from_frame = a.grid.knot_t[1], w2.to_frame = a.grid.knot_t[2], w2.bpm = 126.0, w2.period = p2;
    a.windows = {w1, w2};
    return a;
}

void check_start(double t0) {
    std::printf("fill: first window at frame %.0f\n", t0);
    const DrumAnalysis a = analysis_from(t0);
    const auto entries = proposed_tempo_entries(a, 4);
    CHECK(!entries.empty());
    if (entries.empty()) return;
    CHECK(entries.front().at == 0);

    sonora::analyze::SyncPhase2 p = sonora::analyze::synctracks::phase2::phase2_block(a, 4, true);
    p.kit.preset = "natural";  // the kit planner's figure, not this block's
    std::string why;
    const bool ok = sonora::analyze::sync_phase2_valid(p, why);
    if (!ok) std::fprintf(stderr, "    validator: %s\n", why.c_str());
    CHECK(ok);

    // The map's beats are the grid's from the first window on.
    const std::vector<double> mapped = map_beats(a, entries);
    const std::vector<double> grid = a.grid.beat_times();
    CHECK(mapped.size() == grid.size());
    double worst = 0.0;
    for (std::size_t k = 0; k < grid.size() && k < mapped.size(); ++k) worst = std::max(worst, std::fabs(mapped[k] - grid[k]));
    std::printf("    %zu entries, first at %lld, worst beat vs grid %.3f frames\n", entries.size(),
                static_cast<long long>(entries.front().at), worst);
    CHECK(worst <= 1.0);
    if (!mapped.empty()) CHECK(std::fabs(mapped.front() - t0) <= 1.0);
}

// A first window too close to frame 0 for a lead-in bar: the tempo runs back.
void check_carried_back() {
    std::printf("fill: first window at frame 10, no lead-in fits\n");
    const DrumAnalysis a = analysis_from(10.0);
    const auto entries = proposed_tempo_entries(a, 4);
    CHECK(!entries.empty());
    if (entries.empty()) return;
    CHECK(entries.front().at == 0);
    const std::vector<double> mapped = map_beats(a, entries);
    CHECK(!mapped.empty());
    if (!mapped.empty()) CHECK(std::fabs(mapped.front() - 10.0) <= 1.0);
}

}  // namespace

int main() {
    check_start(96000.0);
    check_start(0.0);
    check_carried_back();
    return sync_test::finish("analyze_synctracks_phase2_fill");
}
