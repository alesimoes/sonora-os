// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix Balance time budget (ADR-0315 §4, plan §5 and §7): 180 s for 40
// tracks of 4 minutes, 20 s under SONORA_DSP_QUICK. The full workload is too
// long for a unit test, so this runs 12 overlapping tracks of 30 s through the
// product path with the quick budget, asserts the search ends inside it (plus
// the time its last render and measure need), and prints the figures and what
// they project to for 40 x 4 minutes (the cost is linear in track count and
// in length for the analysis and the render, and quadratic in track count only
// for the masking pairs, which dominate: the projection scales by both). The
// clock decides it, so it carries the `timing` label and runs serial.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>

#include "mixbalance_run.h"

using namespace sonora::analyze;
using namespace sonora::analyze::test;

int main() {
    constexpr int kTracks = 12;
    constexpr double kSeconds = 30.0;
    std::vector<MixTrackInput> tracks;
    double lo = 60.0;
    for (int i = 0; i < kTracks; ++i, lo *= 1.38) {
        MixTrackInput t;
        t.track_id = "t" + std::to_string(i + 1);
        // Neighbouring ranges overlap by a third: real contests for the masking stage.
        t.audio = part_noise({{lo, lo * 1.5}}, 0.05, kSeconds, 100 + std::uint64_t(i), 3.0);
        tracks.push_back(std::move(t));
    }
    MixTarget target;
    check(target_of_tracks(tracks, target), "measurable");
    target.curve.spectrum_db[2] += 4.0;  // an imbalance to work on, so the search does not return at once
    const double budget = quick() ? kMixSearchBudgetSecondsQuick : kMixSearchBudgetSeconds;
    const SearchRun run = search_mix(tracks, target, "t3", budget);
    check(run.ok, "the search runs: " + run.error);
    if (!run.ok) return 1;
    const double n_scale = double(40) / kTracks, len_scale = 240.0 / kSeconds;
    std::printf("mixbalance budget: %d tracks x %.0f s in %.1f s (budget %.0f s), %d evaluations, stopped at budget: %s\n", kTracks,
                kSeconds, run.seconds, budget, run.result.evaluations, run.result.stopped_at_budget ? "yes" : "no");
    std::printf("projected to 40 x 240 s: about %.0f s linear, %.0f s with the masking pairs quadratic (plan bar 180 s)\n",
                run.seconds * n_scale * len_scale, run.seconds * n_scale * n_scale * len_scale);
    // The budget stops the stages; the verified render and measure after it are on top.
    check(run.seconds <= budget + 15.0, "the search ends within its budget and the last verify: " + std::to_string(run.seconds));
    check(run.result.evaluations > 0, "evaluations are counted");
    if (failures() == 0) std::puts("test_analyze_mixbalance_budget: ok");
    return failures() == 0 ? 0 : 1;
}
