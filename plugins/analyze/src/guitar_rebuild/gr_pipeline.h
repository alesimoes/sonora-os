// SPDX-License-Identifier: GPL-3.0-or-later
//
// Guitar Rebuild end to end on audio already in memory (ADR-0379): isolate
// the reference, measure both (six regions, and 1/96 octave), make the targets,
// run the closed loop, and return the proposal and the fine report. The command reads the files and calls this; the tests call it on
// synthetic signals. The source is the guitar bus only (owner, 2026-12-15).
// Offline only; allocates.
#pragma once

#include <atomic>
#include <string>

#include "gr_solver.h"
#include "sonora/analyze/tonematch_report.h"

namespace sonora::analyze::guitar_rebuild {

struct PipelineOptions {
    IsolateMode isolate = IsolateMode::Hpss;
    SolveOptions solve;
};

struct PipelineResult {
    api::RebuildProposal proposal;
    CriteriaResult criteria;
    FineReport fine;
};

// False with `error` for a failure; true with `cancelled` set when the flag
// went up (the result is then not complete).
bool run_guitar_rebuild(const StereoBuffer& reference_region, const StereoBuffer& guitar_bus,
                        const PipelineOptions& opt, PipelineResult& out, bool& cancelled, std::string& error);

}  // namespace sonora::analyze::guitar_rebuild
