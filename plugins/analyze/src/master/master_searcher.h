// SPDX-License-Identifier: GPL-3.0-or-later
//
// The real MasterSearcher (ADR-0318 §5, plan S4): CMA-ES (the ADR-0309
// engine, tonematch/cma_es.h, not a copy) over the chain's bounded
// parameters (master_space.h), normalised to [0, 1] and seeded at the
// analytic first guess, with the real processors rendering the excerpt for
// every candidate.
//
// What the cost is made of (master_search_cost, master_search.h): the sum of
// distance / tolerance of the nine measures, and INFINITE when the crest loss
// is past its limit. The crest limit is a constraint, not a weight, so no
// choice of tolerances or luck can buy loudness with it; the chain that
// comes back is the best one that respects it, and a measure it cannot meet
// is left red with its figure. A neutral level-only chain (no limiting, so
// no crest cost) is always among the candidates, so there is always a chain
// that respects the limit.
//
// The search sees the excerpt, the song is longer: what is compared with the
// target is the excerpt's result moved by what the mix itself differs by
// (whole-song loudness and spectral deviation minus the untreated excerpt's),
// so "target" means the whole song. The pipeline verifies on the whole song
// afterwards (master_pipeline.h). A search that has stopped improving ends there
// (kPlateauGenerations), and the steps that turn out to do nothing are taken out
// by rendering the chain without each (within the budget). The search is deterministic for the
// request's seed; a small pull toward the seed (0.05 x mean displacement)
// prefers the gentler of two equally good chains.
//
// Speed. A render of the excerpt through the real chain costs seconds, so the
// candidates of one CMA-ES generation are rendered in parallel, each worker
// with its own renderer and measurer from the factories (a processor holds
// state and is not shared). The results are folded in candidate order after
// the generation, so the report is the same for any number of workers; with
// no factories, or one worker, everything runs on the calling thread.
// Offline only; allocates.
#pragma once

#include <functional>
#include <memory>

#include "sonora/analyze/master_search.h"

namespace sonora::analyze::master {

// Stop early when every measure is within this share of its tolerance.
constexpr double kConvergedShare = 0.5;
constexpr double kInitialSigma = 0.2;
constexpr double kSeedPull = 0.05;
// Gain calibration before CMA-ES: loudness is nearly linear in the console's
// gain until the limiter bites, so a few corrections land it.
constexpr int kCalibrationSteps = 3;
// One worker per candidate of a generation: with 8, a generation of 12 took two
// rounds and the second left half the threads idle.
constexpr int kMaxWorkers = kSearchPopulation;
// The search stops when this many generations in a row have not lowered the
// best cost by kPlateauGain (a fiftieth of one tolerance). Measured 2026-12-27:
// a 20 s mix found its best chain at evaluation 61 and rendered 239 more.
constexpr int kPlateauGenerations = 6;
constexpr double kPlateauGain = 0.02;
// The steps the search left in the chain that can go for at most this much more
// cost, all together, do: the operator is not handed inserts that do nothing.
constexpr double kIdleStepCost = 0.1;
// The two first guesses (analytic, ADR-0046's table) race when at least this
// many generations are left: each gets kRaceGenerations, the one with the
// better best chain continues. With less budget (QUICK) the one whose
// calibrated seed costs less is the only one searched.
constexpr int kRaceMinGenerations = 6;
constexpr int kRaceGenerations = 2;

using RendererFactory = std::function<std::unique_ptr<MasterRenderer>()>;
using MeasurerFactory = std::function<std::unique_ptr<MasterMeasurer>()>;

class CmaMasterSearcher final : public MasterSearcher {
public:
    CmaMasterSearcher() = default;
    // `workers` > 1 needs both factories; fewer, or a missing factory, is sequential.
    CmaMasterSearcher(RendererFactory renderers, MeasurerFactory measurers, int workers)
        : renderers_(std::move(renderers)), measurers_(std::move(measurers)), workers_(workers) {}

    bool search(const MasterSearchRequest& request, MasterRenderer& renderer, MasterMeasurer& measurer,
                SearchProgress& progress, MasterSearchResult& out, std::string& error) override;

private:
    RendererFactory renderers_;
    MeasurerFactory measurers_;
    int workers_ = 1;
};

}  // namespace sonora::analyze::master
