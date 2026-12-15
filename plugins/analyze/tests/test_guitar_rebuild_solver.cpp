// SPDX-License-Identifier: GPL-3.0-or-later
//
// Guitar Rebuild solver (ADR-0379 §3, plan §7): a synthetic muddy, harsh,
// dull-in-the-presence guitar bus against a synthetic reference; the closed loop
// ends inside every tolerance, and an independent render of its proposal agrees.
// Bounded rounds, no clock.
#include <atomic>
#include <cmath>
#include <cstdio>

#include "gr_fine.h"
#include "gr_pipeline.h"
#include "gr_render.h"
#include "guitar_rebuild_synth.h"

using namespace sonora::analyze;
using namespace sonora::analyze::guitar_rebuild;
using namespace sonora::analyze::test;
namespace api = sonora::api;

namespace {

constexpr double kSeconds = 8.0;

StereoBuffer muddy_harsh_guitar() {
    return bus_from({{80, 150}, {150, 500, 5.0}, {500, 1200}, {1200, 3200, -4.0}, {3200, 3450, 4.0}, {3450, 5000, -4.0}, {5000, 9000, 3.0}},
                    0.1, kSeconds, 41);
}

StereoBuffer reference_mix() {
    return bus_from({{80, 150}, {150, 500}, {500, 1200}, {1200, 3500, 1.0}, {3500, 5000}, {5000, 9000, -3.0}}, 0.1, kSeconds, 42, -4.0);
}

void test_closed_loop_meets_the_criteria() {
    PipelineOptions opt;
    opt.isolate = IsolateMode::None;  // the reference is already the guitars
    PipelineResult out;
    bool cancelled = true;
    std::string err;
    const StereoBuffer guitar = muddy_harsh_guitar();
    check(run_guitar_rebuild(reference_mix(), guitar, opt, out, cancelled, err) && !cancelled, "solved: " + err);
    for (const auto& f : out.criteria.failures) std::fprintf(stderr, "  miss: %s\n", f.c_str());
    std::fprintf(stderr, "  rounds %d, renders %d, bells %zu, smoothed residual %.2f dB (raw %.2f), %d raw runs over tolerance\n",
                 out.fine.rounds_run, out.fine.renders, out.fine.eq.bells.size(), out.fine.eq.max_smoothed_db, out.fine.eq.max_raw_db,
                 out.fine.eq.unresolved_runs);
    check(out.criteria.met, "every criterion is met");
    check(out.fine.rounds_run >= 1 && out.fine.rounds_run <= opt.solve.rounds, "the loop is bounded by its rounds");
    check(out.fine.eq.bells.size() >= 1 && out.fine.eq.bells.size() <= kFineMaxBells, "bells within the budget");
    check(out.proposal.corrective_eq.size() <= api::kMaxRebuildEqBands, "the contract holds at most six");

    // Independent check: a fresh renderer, the full chain as the report lists it.
    api::RebuildProposal full;
    full.corrective_eq = out.fine.eq.bells;
    full.layers = out.proposal.layers;
    ProposalRenderer renderer;
    StereoBuffer rendered;
    check(renderer.render(full, guitar, rendered, err), "re-rendered: " + err);
    SignalMeasure before, after;
    check(measure_signal(guitar, before, err) && measure_signal(rendered, after, err), "measured again: " + err);
    const CriteriaResult again = evaluate_criteria(out.proposal.target, before, after);
    for (const auto& f : again.failures) std::fprintf(stderr, "  re-render miss: %s\n", f.c_str());
    check(again.met, "an independent render of the listed chain meets the coarse criteria too");
    FineCurve fine;
    check(measure_fine(rendered, false, fine, err), "fine curve of the re-render");
    FineEq resid;
    resid.residual_db.resize(fine.db.size());
    for (std::size_t i = 0; i < fine.db.size(); ++i) resid.residual_db[i] = out.fine.target.live[i] ? out.fine.target.db[i] - fine.db[i] : 0.0;
    summarise_fine(resid);
    check(resid.max_smoothed_db <= kFineTolDb, "fine residual of the re-render within 1.5 dB (got " + std::to_string(resid.max_smoothed_db) + ")");
    check(std::fabs(resid.max_smoothed_db - out.fine.eq.max_smoothed_db) < 0.05, "and the same as the report's");
    // The cut the muddy body needs, the fizz held down.
    const auto B = static_cast<std::size_t>(api::RebuildRegion::Body), Z = static_cast<std::size_t>(api::RebuildRegion::Fizz);
    check(out.proposal.predicted.measure.band_db[B] < out.proposal.current.band_db[B] - 1.0, "the body is brought down");
    check(out.proposal.predicted.measure.band_db[Z] <= out.proposal.target.band_db[Z] + opt.solve.tolerance_db, "fizz ends no higher than its target plus the tolerance");
    check(std::fabs(out.proposal.predicted.loudness_delta_lu) <= kLoudnessTolLu, "loudness within 0.5 LU");
    std::string why;
    api::RebuildProposal back;
    check(api::validate_rebuild_proposal(out.proposal, why), "the proposal is valid for the contract: " + why);
    check(api::decode_rebuild_proposal(api::encode_rebuild_proposal(out.proposal), back, why) && back == out.proposal, "and survives its JSON: " + why);
    check(!out.fine.target.noise_db.empty() && !out.fine.reference.noise_db.empty(), "the noise of the estimate is carried");
}

void test_cancel_is_honoured() {
    std::atomic<bool> stop{true};
    PipelineOptions opt;
    opt.isolate = IsolateMode::None;
    opt.solve.cancel = &stop;
    PipelineResult out;
    bool cancelled = false;
    std::string err;
    check(run_guitar_rebuild(reference_mix(), muddy_harsh_guitar(), opt, out, cancelled, err) && cancelled, "a raised flag ends the loop at once");
}

}  // namespace

int main() {
    test_closed_loop_meets_the_criteria();
    test_cancel_is_honoured();
    if (failures() == 0) std::puts("dsp_guitar_rebuild_solver: ok");
    return failures() == 0 ? 0 : 1;
}
