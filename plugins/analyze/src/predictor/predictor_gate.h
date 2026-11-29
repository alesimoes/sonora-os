// SPDX-License-Identifier: GPL-3.0-or-later
//
// The ship gate of a tone parameter predictor head (ADR-0310 §7, plan
// ai.tone_match_predictor P5): a measurement, not a test. For held-out
// synthetic targets with known settings, the product's own pipeline
// (run_tonematch: the reference measured as a reference, the CMA-ES search,
// the same residuals and verdicts) runs twice with the same generator seed,
// without the predictor and with it, and each run's progress is recorded:
// the evaluation at which the best chain so far first reached each verdict.
//
// A target is the job's seeded clip rendered through a chain drawn by
// render-batch's sampler (render_batch.h sample_chain) from a seed the
// training data never used; the search gets the dry clip as its DI. What is
// judged is the worst verdict of the best chain's residuals.
//
// This file only measures. The decision (median saving of evaluations at
// least 30 % and no target ending worse) is taken from these rows by
// training/predictor/gate.py, which writes the report; a head enters the
// model manifest only when that report says it passed.
//
// Offline, control thread; nothing here is reachable from a process().
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "render_batch.h"
#include "sonora/analyze/param_predictor.h"
#include "sonora/analyze/tone_search.h"

namespace sonora::analyze::predictor_gate {

constexpr int kJobSchema = 1;
constexpr int kRowsSchema = 1;

struct Job {
    InstrumentClass cls = InstrumentClass::Guitar;
    std::uint64_t seed = 0;                 // of the targets' settings
    std::int64_t first = 0, count = 0;      // target indices [first, first + count)
    std::vector<std::uint64_t> rng_seeds;   // the search generator's, one pair of runs each
    int budget = kSearchBudget;
    render_batch::SyntheticSource source;   // the clip
};

bool parse_job(const std::string& text, Job& out, std::string& error);

// One search, as its progress showed it. 0 = never reached.
struct Trace {
    Verdict final_verdict = Verdict::Red;
    int evaluations = 0;
    int first_amber = 0;  // first evaluation whose best chain was amber or better
    int first_green = 0;
    double cost = 0.0;
};

struct Row {
    std::int64_t index = 0;
    std::uint64_t rng_seed = 0;
    Trace off, warm;
    bool used = false;       // the prediction was accepted as the warm start
    std::string model_id;    // when used
    std::string reason;      // when not
    // First evaluation of the warm run whose best cost was at or under the
    // off run's final cost; 0 = never. Reported beside the verdicts: a
    // verdict has three levels and hides most of a search's progress.
    int reach_off_cost = 0;
};

// Records a search's progress; `target_cost` < 0 records no cost crossing.
class TraceProgress final : public SearchProgress {
public:
    explicit TraceProgress(double target_cost = -1.0) : target_cost_(target_cost) {}
    void on_evaluation(int evaluation, int budget, double best_cost,
                       const std::vector<FeatureResidual>& best) override;
    bool cancelled() const override { return false; }
    const Trace& trace() const { return trace_; }
    int reached_target() const { return reached_; }

private:
    double target_cost_;
    Trace trace_;
    int reached_ = 0;
};

// The worst verdict of a chain's residuals, at the precision the report
// stores them (float), so a trace agrees with the report's verdicts.
Verdict worst_verdict(const std::vector<FeatureResidual>& residuals);

// Both runs for target `index` and one generator seed. `predictor` may be
// null (the warm run then reports why, and equals the off run).
bool run_pair(const Job& job, const MonoBuffer& clip, std::int64_t index, std::uint64_t rng_seed,
              ChainRenderer& renderer, ToneSearcher& searcher, ParamPredictor* predictor, Row& out,
              std::string& error);

std::string header_line(const Job& job);
std::string row_line(const Row& row);

}  // namespace sonora::analyze::predictor_gate
