// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tonematch pass from decoded audio to a report (ADR-0309): measure the
// reference region, start from the seed chain, let the searcher move its
// parameters, and write the honest residuals. The command (app/cmd_tonematch)
// does files, arguments and exit codes around it; tests drive it with
// synthetic buffers. Offline only.
#pragma once

#include <optional>
#include <string>

#include "sonora/analyze/instrument_profile.h"
#include "sonora/analyze/param_predictor.h"
#include "sonora/analyze/tone_search.h"
#include "sonora/analyze/tonematch_report.h"
#include "tone_model.h"

namespace sonora::analyze::tonematch {

// The search renders the DI hundreds of times, so it uses at most this much
// of it (measured: 20 s of DI costs ~220 ms per evaluation, over the plan's
// 60 s for 400). The report's region and reference are not shortened.
constexpr double kSearchDiSeconds = 12.0;
// The saturator's oversampling in the seed: eco (2x). Part of the proposal, so
// what is measured is what Apply sets.
constexpr double kSaturatorQuality = 0.0;

struct PipelineInput {
    InstrumentProfile profile;
    std::string reference_name;  // echoed verbatim, never parsed
    double region_start_s = 0.0;
    double region_end_s = 0.0;
    IsolateMode isolate = IsolateMode::Hpss;
    MonoBuffer reference;  // the region, isolated, any rate
    MonoBuffer di;         // the operator's DI, any rate
    bool captures_installed = false;
    int budget = kSearchBudget;
    std::uint64_t rng_seed = kSearchSeed;
    // Optional warm start (tone_model.h); null = the baseline seed.
    ToneModel* model = nullptr;
    // ADR-0310: unset = the pass is not asked about a warm start (no report
    // field); set = resolve it (off never calls `predictor`).
    std::optional<WarmStartMode> warm_mode;
    ParamPredictor* predictor = nullptr;
};

// The chain a search starts from when no capture seeds it (ADR-0309 §3):
// pre-EQ (two bells' gains), saturator (drive, shape, mode, focus, tone, at
// the standard 4x quality so what is measured is what Apply sets), post-EQ
// (four bells). The cab is left out: with no impulse response installed it
// is a unit impulse, and a step that does nothing is clutter. The amp slot
// is left out until a capture seeds it (ADR-0072; follow-up).
ChainProposal guitar_seed_chain(const InstrumentProfile& profile);

// Residual rows with float-rounded figures (the report goes through a float,
// and a verdict must survive it) and an honest note on every row that is not
// green.
void finalise_residuals(const InstrumentProfile& profile, bool captures_installed, ChainProposal& proposal);

// False with `error` when a stage fails (empty or silent audio, a renderer
// error). `cancelled` is set when the searcher stopped for the progress
// sink's cancel; the report is then not meant to be written.
bool run_tonematch(const PipelineInput& in, ChainRenderer& renderer, ToneSearcher& searcher, SearchProgress& progress,
                   TonematchReport& report, bool& cancelled, std::string& error);

}  // namespace sonora::analyze::tonematch
