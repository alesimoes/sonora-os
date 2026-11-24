// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Seat search (ADR-0312 §4): CMA-ES (Hansen, "The CMA Evolution Strategy:
// A Tutorial", arXiv:1604.00772; tonematch's implementation, reused) over the
// values of the allowed natives, rendering the vocal through the real
// processors and measuring the nine features on every candidate.
//
// - The start is the seed chain with its level calibrated: loudness is nearly
//   linear in gain, so two corrections of the make-up reach the target level
//   before the search spends an evaluation on it.
// - The search runs on an excerpt (the densest 8 s of the region); the
//   report's `before` and `after` are the whole region's, measured once each.
// - The cost is the sum of weight * distance / tolerance over the judged
//   features (the level counts three times: it is the one the plan calls the
//   point of the pass), plus a small pull toward the seed, so of two chains
//   that fit equally the gentler one wins.
// - Deterministic: a fixed seed, no threads, our own normal deviates.
// - A search that ends red is a success with honest residuals; only a failure
//   (a silent or too-short region, a renderer error) is `false`.
// Offline only; allocates.
#pragma once

#include <string>
#include <vector>

#include "seat_eval.h"
#include "seat_measure.h"
#include "sonora/analyze/vocal_glue.h"

namespace sonora::analyze::vocalglue {

// 8 s: 12 s put 300 evaluations at 180-215 s of CPU, over the 150 s ceiling (measured).
constexpr double kSeatExcerptSeconds = 8.0;
constexpr double kSeatConvergedShare = 0.5;  // every judged feature within half its tolerance
constexpr double kSeatSeedPull = 0.03;

// What the contract's request cannot carry: the bed split into the tracks that
// may take a cut and the rest, the target curve, ducking. With none of it the
// search proposes no cuts, no ducking and the built-in curve.
struct SeatSearchExtras {
    BedSet bed;
    SeatTarget target = builtin_seat_target();
    bool ducking = false;
    std::string duck_bus;
};

class CmaSeatSearcher final : public VocalSeatSearcher {
public:
    explicit CmaSeatSearcher(SeatSearchExtras extras = {}) : extras_(std::move(extras)) {}

    bool search(const SeatSearchRequest& request, SearchProgress& progress, SeatSearchResult& out,
                std::string& error) override;

    // The `after` render of the last search, whole region: what an A/B preview plays.
    const SeatRender& best_render() const { return best_render_; }
    // The values behind the proposal, for the planner's reasons and a test.
    const SeatPoint& best_point() const { return best_point_; }

private:
    SeatSearchExtras extras_;
    SeatRender best_render_;
    SeatPoint best_point_{};
};

// Sum of weight * distance / tolerance over the residuals; infinite on a non-finite distance.
double seat_cost(const std::vector<FeatureResidual>& residuals);

}  // namespace sonora::analyze::vocalglue
