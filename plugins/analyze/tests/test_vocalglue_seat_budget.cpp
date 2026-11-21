// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Seat time budget (ADR-0312 §4: at most 300 evaluations, 40 under
// SONORA_DSP_QUICK). The plan states no time for Seat; this holds the same bar
// tonematch has, 300 evaluations in at most 60 s on a 30 s region, as a
// number to print (met or NOT met on this machine), and holds two things that
// do not move with the machine's load (the way test_tonematch_budget.cpp does,
// after its wall-clock version failed unrelated PRs):
//  - the search's per-evaluation CPU cost against one evaluation of the
//    all-stages-on chain timed in this process, best of several: the ratio
//    catches a search that adds work per evaluation (it stays near 1: a
//    candidate has at most the stages of that chain);
//  - a gross ceiling, 2.5 times the 60 s, on the CPU time scaled to 300.
// CPU time of the process, never the wall clock. A sanitizer build slows the
// code by a factor nobody knows: figures printed, SKIP (77); the Release
// build holds the bars.
#include <algorithm>
#include <cstdio>
#include <ctime>

#include "seat_searcher.h"
#include "seat_synth.h"

using namespace sonora::analyze;
using namespace sonora::analyze::seattest;
namespace vg = sonora::analyze::vocalglue;

namespace {

constexpr int kRepeats = 5;
constexpr double kMaxRatio = 2.0;
constexpr double kPlanBarS = 60.0;
constexpr double kGrossFactor = 2.5;
constexpr int kBudgetFull = 300;
constexpr int kSkip = 77;

double cpu_now() {
    timespec ts{};
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
    return double(ts.tv_sec) + 1e-9 * double(ts.tv_nsec);
}

class Stamped final : public SearchProgress {
public:
    void on_evaluation(int e, int, double, const std::vector<FeatureResidual>&) override {
        const double now = cpu_now();
        if (first_evals_ == 0) {
            first_ = now;
            first_evals_ = e;
        }
        last_ = now;
        last_evals_ = e;
    }
    bool cancelled() const override { return false; }
    double span_s() const { return last_ - first_; }
    int counted() const { return last_evals_ - first_evals_; }

private:
    double first_ = 0.0, last_ = 0.0;
    int first_evals_ = 0, last_evals_ = 0;
};

Buf music_bed(std::size_t n, std::uint64_t seed) {
    Buf x = pink(n, seed);
    const double a = std::exp(-2.0 * vgtest::kPi * 800.0 / kRate);
    double y = 0.0;
    for (float& v : x) {
        y = (1.0 - a) * double(v) + a * y;
        v = static_cast<float>(y);
    }
    return x;
}

}  // namespace

int main() {
    VoiceSpec vs;
    vs.seconds = 30.0;
    vs.seed = 71;
    vs.bursts = true;
    const Buf vocal = voice(vs);
    const Buf bed = scaled(music_bed(vocal.size(), 72), lufs(vocal) - 3.0 - lufs(music_bed(vocal.size(), 72)));
    const int budget = quick() ? kSeatSearchBudgetQuick : kBudgetFull;

    // One evaluation of the all-stages-on chain on the 12 s excerpt the search uses.
    const std::size_t ex = static_cast<std::size_t>(vg::kSeatExcerptSeconds * kRate);
    const Buf cut_vocal(vocal.begin(), vocal.begin() + static_cast<std::ptrdiff_t>(ex));
    vg::BedSet cut_bed;
    cut_bed.rest.assign(bed.begin(), bed.begin() + static_cast<std::ptrdiff_t>(ex));
    vg::SeatSpaceOptions so;
    so.vocal_rms_db = -20.0;
    const vg::SeatSpace space(so);
    vg::SeatPoint full = space.seed();
    full[vg::kDimDeessThr] = -20.0;
    full[vg::kDimSatDrive] = 4.0;
    full[vg::kDimVbDepth] = 30.0;
    vg::SeatEvaluator ev(space, kRate);
    vg::SeatMeter meter;
    std::string err;
    if (!meter.prepare(kRate, cut_vocal, vg::builtin_seat_target(), err)) {
        std::fprintf(stderr, "prepare: %s\n", err.c_str());
        return 1;
    }
    vg::SeatRender r;
    VocalSeatFeatures f;
    ev.render(full, cut_vocal, cut_bed, r, err);  // warm: the stages are built
    double render_ms = 1e9, measure_ms = 1e9;
    for (int i = 0; i < kRepeats; ++i) {
        double t0 = cpu_now();
        if (!ev.render(full, cut_vocal, cut_bed, r, err)) {
            std::fprintf(stderr, "render: %s\n", err.c_str());
            return 1;
        }
        render_ms = std::min(render_ms, 1000.0 * (cpu_now() - t0));
        vg::SeatSignals sg;
        sg.vocal = &r.vocal;
        sg.bed = &r.bed;
        sg.returns = &r.returns;
        sg.rt60_s = r.rt60_s;
        t0 = cpu_now();
        meter.measure(sg, f, err);
        measure_ms = std::min(measure_ms, 1000.0 * (cpu_now() - t0));
    }
    const double full_eval_ms = render_ms + measure_ms;
    std::printf("seat budget: one all-stages evaluation on %.0f s: render %.0f ms, measure %.0f ms (CPU, best of %d)\n",
                vg::kSeatExcerptSeconds, render_ms, measure_ms, kRepeats);

    vg::CmaSeatSearcher searcher;
    Stamped progress;
    SeatSearchRequest req;
    req.vocal = mono(vocal);
    req.bed = mono(bed);
    req.budget = budget;
    SeatSearchResult out;
    const double t0 = cpu_now();
    if (!searcher.search(req, progress, out, err)) {
        std::fprintf(stderr, "search failed: %s\n", err.c_str());
        return 1;
    }
    const double total_s = cpu_now() - t0;
    const double per_eval_ms = 1000.0 * progress.span_s() / std::max(progress.counted(), 1);
    const double at_300_s = per_eval_ms * kBudgetFull / 1000.0;
    const double ratio = per_eval_ms / std::max(full_eval_ms, 1e-3);
    std::printf("seat budget: 30 s region, %d evaluations in %.1f s CPU (before, after and set-up included) = %.0f ms each "
                "(%.2fx one all-stages evaluation); 300 would take %.1f s: the %.0f s bar is %s on this machine now\n",
                out.evaluations, total_s, per_eval_ms, ratio, at_300_s, kPlanBarS, at_300_s <= kPlanBarS ? "met" : "NOT met");
    (void)kSkip;
#if SONORA_SANITIZED
    std::puts("SKIP: sanitizer build, the time bars are held by the Release build");
    return kSkip;
#else
    int rc = 0;
    if (at_300_s > kGrossFactor * kPlanBarS) {
        std::fprintf(stderr, "FAIL: %.1f s CPU for 300 evaluations is over %.0f s\n", at_300_s, kGrossFactor * kPlanBarS);
        rc = 1;
    }
    if (ratio > kMaxRatio) {
        std::fprintf(stderr, "FAIL: an evaluation costs %.2fx the all-stages chain (bar %.1fx): the search adds work per evaluation\n", ratio, kMaxRatio);
        rc = 1;
    }
    return rc;
#endif
}
