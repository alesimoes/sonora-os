// SPDX-License-Identifier: GPL-3.0-or-later
//
// The predictor's ship gate (src/predictor/predictor_gate.h): the job is
// refused when it is not one, a trace records the first evaluation at each
// verdict and the first at a target cost, and a pair of runs without a model
// is one search run twice, so a saving the gate measures is the model's and
// never the pairing's.
#include <cstdio>
#include <string>
#include <vector>

#include "chain_renderer.h"
#include "predictor_gate.h"
#include "tone_searcher.h"

namespace {

using namespace sonora::analyze;
namespace pg = sonora::analyze::predictor_gate;

int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

FeatureResidual residual(double distance, double tolerance) {
    FeatureResidual r;
    r.family = "spectrum";
    r.value = "fine_db";
    r.distance = distance;
    r.tolerance = tolerance;
    r.verdict = verdict_for(distance, tolerance);
    return r;
}

void test_job() {
    pg::Job job;
    std::string error;
    const char* good = R"({"schema":1,"class":"guitar","seed":9,"first":3,"count":2,"budget":40,
        "rng_seeds":[1,2,3],"source":{"kind":"synthetic","seconds":2.5,"seed":77}})";
    check(pg::parse_job(good, job, error), "a whole job is read");
    check(job.seed == 9 && job.first == 3 && job.count == 2 && job.budget == 40 && job.rng_seeds.size() == 3 &&
              job.source.seed == 77 && job.source.seconds == 2.5,
          "with its fields");
    const char* const bad[] = {
        R"({"schema":2,"count":1,"rng_seeds":[1]})",
        R"({"schema":1,"count":1})",
        R"({"schema":1,"rng_seeds":[1]})",
        R"({"schema":1,"count":1,"rng_seeds":[]})",
        R"({"schema":1,"count":1,"rng_seeds":[1],"budget":0})",
        R"({"schema":1,"count":1,"rng_seeds":[1],"class":"kick"})",
        R"({"schema":1,"count":1,"rng_seeds":[1],"source":{"kind":"wav"}})",
        R"({"schema":1,"count":1,"rng_seeds":[1],"surprise":true})",
        "[]",
    };
    for (const char* text : bad) {
        error.clear();
        check(!pg::parse_job(text, job, error) && !error.empty(), text);
    }
}

void test_trace() {
    check(pg::worst_verdict({}) == Verdict::Red, "nothing judged is not a match");
    check(pg::worst_verdict({residual(0.5, 1.0), residual(1.5, 1.0)}) == Verdict::Amber, "the worst residual speaks");
    pg::TraceProgress t(2.0);
    t.on_evaluation(1, 10, 9.0, {residual(3.0, 1.0)});
    t.on_evaluation(2, 10, 9.0, {residual(3.0, 1.0)});
    t.on_evaluation(3, 10, 4.0, {residual(1.5, 1.0)});
    t.on_evaluation(4, 10, 2.0, {residual(1.2, 1.0)});
    t.on_evaluation(5, 10, 1.0, {residual(0.5, 1.0)});
    t.on_evaluation(6, 10, 1.0, {residual(0.5, 1.0)});
    const pg::Trace& tr = t.trace();
    check(tr.first_amber == 3 && tr.first_green == 5, "the first evaluation at each verdict");
    check(tr.final_verdict == Verdict::Green && tr.evaluations == 6 && tr.cost == 1.0, "and where it ended");
    check(t.reached_target() == 4, "the first evaluation at the target cost");
    pg::TraceProgress never;
    never.on_evaluation(1, 2, 9.0, {residual(3.0, 1.0)});
    check(never.trace().first_amber == 0 && never.trace().first_green == 0 && never.reached_target() == 0,
          "0 for what was never reached");
}

// The real renderer, extractor and search, a few evaluations: without a
// model the warm run is the off run.
void test_pair_without_a_model() {
    pg::Job job;
    job.seed = 4242;
    job.count = 1;
    job.budget = 5;
    job.rng_seeds = {11};
    job.source.seconds = 2.0;
    job.source.seed = 5;
    render_batch::Job clip_job;
    clip_job.synthetic_source = job.source;
    MonoBuffer clip;
    std::string error;
    check(render_batch::make_clip(clip_job, clip, error), "the clip");
    tonematch::NativeChainRenderer renderer;
    tonematch::CmaToneSearcher searcher;
    pg::Row row;
    check(pg::run_pair(job, clip, 0, 11, renderer, searcher, nullptr, row, error), "the pair runs");
    if (!error.empty()) std::fprintf(stderr, "  %s\n", error.c_str());
    check(!row.used && !row.reason.empty(), "no model: the reason is recorded");
    check(row.off.evaluations == 5 && row.warm.evaluations == row.off.evaluations, "both runs spend the budget");
    check(row.off.cost == row.warm.cost && row.off.final_verdict == row.warm.final_verdict &&
              row.off.first_amber == row.warm.first_amber && row.off.first_green == row.warm.first_green,
          "and are the same search");
    check(row.reach_off_cost > 0 && row.reach_off_cost <= 5, "which reaches its own final cost");
    const std::string line = pg::row_line(row);
    check(line.find("\"used\":false") != std::string::npos && line.find("\"off\":{\"verdict\":") != std::string::npos,
          "the row is one JSON line");
    check(pg::header_line(job).find("\"rng_seeds\":[11]") != std::string::npos, "the header names the seeds");
}

}  // namespace

int main() {
    test_job();
    test_trace();
    test_pair_without_a_model();
    if (failures == 0) std::printf("analyze_predictor_gate: ok\n");
    return failures == 0 ? 0 : 1;
}
