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
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string>

#include "sonora/analyze/tone_search_fakes.h"
#include "tone_searcher.h"
#include "tonematch_pipeline.h"
#include "tonematch_synth.h"

using namespace sonora::analyze;
using namespace sonora::analyze::test;
namespace tmt = sonora::analyze::tonematch;

namespace {
double since(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

// The searcher's own span, first to last evaluation: reading the reference,
// tracking the DI's notes and the seed's first render are one-off, not 400x.
class StampedProgress final : public SearchProgress {
public:
    void on_evaluation(int evaluation, int, double, const std::vector<FeatureResidual>&) override {
        const auto now = std::chrono::steady_clock::now();
        if (evaluation == 1) first_ = now;
        last_ = now;
    }
    bool cancelled() const override { return false; }
    double span_s() const { return std::chrono::duration<double>(last_ - first_).count(); }

private:
    std::chrono::steady_clock::time_point first_{}, last_{};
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

    // One evaluation split: render the seed chain, then measure it.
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
        auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 5; ++i) r.render(seed, cut, out, err);
        const double render_ms = 200.0 * since(t0);
        ex.set_note_hint(tmt::di_note_hint(cut));
        t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 5; ++i) ex.extract(out, in.profile, f, err);
        std::printf("tonematch budget: one evaluation on %.0f s of DI: render %.0f ms, measure %.0f ms\n", tmt::kSearchDiSeconds,
                    render_ms, 200.0 * since(t0));
    }

    tmt::NativeChainRenderer renderer;
    tmt::CmaToneSearcher searcher;
    StampedProgress progress;
    TonematchReport report;
    bool cancelled = false;
    std::string err;
    const auto t0 = std::chrono::steady_clock::now();
    if (!tmt::run_tonematch(in, renderer, searcher, progress, report, cancelled, err)) {
        std::fprintf(stderr, "run failed: %s\n", err.c_str());
        return 1;
    }
    const double s = since(t0);
    const double per_eval_ms = 1000.0 * progress.span_s() / std::max(report.evaluations - 1, 1);
    const double at_400 = per_eval_ms * kSearchBudget / 1000.0;
    std::printf("tonematch budget: 20 s region and DI, %d evaluations in %.1f s = %.0f ms each; 400 would take %.1f s (bar 60 s)\n",
                report.evaluations, s, per_eval_ms, at_400);
    if (at_400 > 60.0) {
        std::fprintf(stderr, "FAIL: %.1f s for 400 evaluations is over the 60 s bar\n", at_400);
        return 1;
    }
    return 0;
}
