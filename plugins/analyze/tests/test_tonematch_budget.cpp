// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tonematch time budget (ADR-0309 §4, plan §5 and §7): the pass on a 20 s
// region and a 20 s DI renders the seed chain and measures every feature,
// hundreds of times. The plan's target is 400 evaluations in at most 60 s.
// This runs the product path (the pipeline, which caps the DI the search uses
// at kSearchDiSeconds) for 400 evaluations, or 60 under SONORA_DSP_QUICK, and
// asserts the per-evaluation cost scales to the bar. It depends on the clock
// by nature, so it carries the `timing` label and runs serial (testing rules);
// the figures, with the render/measure split of one evaluation, go to stdout
// for the PR.
//
// What is held, and why it does not move with the load (measured: wall time
// doubled under 16 busy loops and 3 of 5 idle-ish runs were already over the
// bar; CPU time still grew 1.8x there, from SMT sharing):
//  - the search's per-evaluation cost against one seed evaluation (a render and
//    a measure of the same DI) timed in this same process, best of several. The
//    ratio stayed within 1.1x-1.4x from idle to 16 busy loops, and it catches a
//    search that adds work per evaluation;
//  - a gross-regression ceiling on the search's CPU time, kGrossFactor times the
//    plan's 60 s, which a loaded machine does not reach (117 s at most under 16
//    busy loops, against 150 s).
// The plan's exact 60 s is machine speed, so it is printed as met or not met
// and not held here; the quiet-machine nightly figures are where it is read.
// A sanitizer build slows the code by a factor nobody knows (the root
// CMakeLists.txt's SONORA_SANITIZED, as for the native suites' time bars): the
// figures are printed and the test reports SKIP (77); the Release build holds
// the two bars above.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <string>

#include "sonora/analyze/tone_search_fakes.h"
#include "tone_searcher.h"
#include "tonematch_pipeline.h"
#include "tonematch_synth.h"

using namespace sonora::analyze;
using namespace sonora::analyze::test;
namespace tmt = sonora::analyze::tonematch;

namespace {
constexpr int kSeedRepeats = 5;
constexpr double kMaxEvalOverSeed = 2.0;
constexpr double kPlanBarS = 60.0;
constexpr double kGrossFactor = 2.5;
constexpr int kSkip = 77;  // ctest SKIP_RETURN_CODE (cmake/tonematch.cmake)

double cpu_now() {
    timespec ts{};
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
    return double(ts.tv_sec) + 1e-9 * double(ts.tv_nsec);
}
double since(double t0) { return cpu_now() - t0; }

// The searcher's own CPU span, first to last evaluation: reading the reference,
// tracking the DI's notes and the seed's first render are one-off, not 400x.
class StampedProgress final : public SearchProgress {
public:
    void on_evaluation(int evaluation, int, double, const std::vector<FeatureResidual>&) override {
        const double now = cpu_now();
        if (evaluation == 1) first_ = now;
        last_ = now;
    }
    bool cancelled() const override { return false; }
    double span_s() const { return last_ - first_; }

private:
    double first_ = 0.0, last_ = 0.0;
};
}  // namespace

int main() {
    const MonoBuffer di = synth_di(20.0, 7, 1.3);
    const ChainProposal target = chain_of({
        step("eq", {{"bell1_gain", -3.0}, {"bell3_gain", 4.0}, {"bell2_on", 0.0}, {"bell4_on", 0.0}}),
        step("saturator", {{"drive", 26.0}, {"shape", 2.0}, {"mode", 0.0}, {"focus", 3000.0}, {"tone", 5.0}, {"quality", tmt::kSaturatorQuality}}),
        step("eq", {{"bell1_freq", 250.0}, {"bell1_gain", 5.0}, {"bell2_freq", 1000.0}, {"bell2_gain", -6.0},
                    {"bell3_freq", 3000.0}, {"bell3_gain", 4.0}, {"bell4_freq", 8000.0}, {"bell4_gain", -4.0}}),
    });
    tmt::PipelineInput in;
    in.profile = guitar_profile();
    in.reference_name = "synthetic";
    in.region_start_s = 0.0;
    in.region_end_s = 20.0;
    in.isolate = IsolateMode::None;
    in.di = di;
    if (!render_through(target, di, in.reference)) return 1;
    in.budget = quick() ? kSearchBudgetQuick : kSearchBudget;

    // One evaluation split: render the seed chain, then measure it. The best of
    // several repeats is the cost with the least interference.
    double seed_eval_ms = 0.0;
    {
        tmt::NativeChainRenderer r;
        tmt::ToneFeatureExtractor ex;
        MonoBuffer out;
        FeatureSet f;
        std::string err;
        MonoBuffer cut = di;
        cut.samples.resize(static_cast<std::size_t>(tmt::kSearchDiSeconds * kSynthRate));
        const ChainProposal seed = tmt::guitar_seed_chain(in.profile);
        r.render(seed, cut, out, err);  // warm: the stages are built
        ex.set_note_hint(tmt::di_note_hint(cut));
        double render_ms = 1e9, measure_ms = 1e9;
        for (int i = 0; i < kSeedRepeats; ++i) {
            double t0 = cpu_now();
            r.render(seed, cut, out, err);
            render_ms = std::min(render_ms, 1000.0 * since(t0));
            t0 = cpu_now();
            ex.extract(out, in.profile, f, err);
            measure_ms = std::min(measure_ms, 1000.0 * since(t0));
        }
        seed_eval_ms = render_ms + measure_ms;
        std::printf("tonematch budget: one evaluation on %.0f s of DI: render %.0f ms, measure %.0f ms (CPU, best of %d)\n",
                    tmt::kSearchDiSeconds, render_ms, measure_ms, kSeedRepeats);
    }

    tmt::NativeChainRenderer renderer;
    tmt::CmaToneSearcher searcher;
    StampedProgress progress;
    TonematchReport report;
    bool cancelled = false;
    std::string err;
    const double t0 = cpu_now();
    if (!tmt::run_tonematch(in, renderer, searcher, progress, report, cancelled, err)) {
        std::fprintf(stderr, "run failed: %s\n", err.c_str());
        return 1;
    }
    const double s = since(t0);
    const double per_eval_ms = 1000.0 * progress.span_s() / std::max(report.evaluations - 1, 1);
    const double at_400 = per_eval_ms * kSearchBudget / 1000.0;
    const double ratio = per_eval_ms / std::max(seed_eval_ms, 1e-3);
    std::printf("tonematch budget: 20 s region and DI, %d evaluations in %.1f s CPU = %.0f ms each (%.2fx one seed evaluation); "
                "400 would take %.1f s: the plan's %.0f s bar is %s on this machine now\n",
                report.evaluations, s, per_eval_ms, ratio, at_400, kPlanBarS, at_400 <= kPlanBarS ? "met" : "NOT met");
#if SONORA_SANITIZED
    std::puts("SKIP: sanitizer build, the time bars are held by the Release build");
    return kSkip;
#else
    int rc = 0;
    if (at_400 > kGrossFactor * kPlanBarS) {
        std::fprintf(stderr, "FAIL: %.1f s CPU for 400 evaluations is over %.0f s, %.1fx the plan's bar\n", at_400, kGrossFactor * kPlanBarS,
                     kGrossFactor);
        rc = 1;
    }
    if (ratio > kMaxEvalOverSeed) {
        std::fprintf(stderr, "FAIL: an evaluation costs %.2fx the seed's render + measure (bar %.1fx): the search adds work per evaluation\n",
                     ratio, kMaxEvalOverSeed);
        rc = 1;
    }
    return rc;
#endif
}
