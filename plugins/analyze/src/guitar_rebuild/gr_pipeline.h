// SPDX-License-Identifier: GPL-3.0-or-later
//
// Guitar Rebuild end to end on audio already in memory (ADR-0379 §5, §6):
// isolate the reference; measure it and the guitar bounce (six regions and the
// 1/96-octave curve); make the target; solve the two layer sends; run the
// closed-loop spectral match on an excerpt of the bounce; make the bell chain
// preview of the final curve; filter the whole bounce; judge the result with
// the contract's rebuild_within_tolerance. The command reads the files and
// writes the render (gr_render_files.h); the tests call this on synthetic
// signals. The source is the guitar bus only. Offline only; allocates.
#pragma once

#include <atomic>
#include <string>
#include <utility>
#include <vector>

#include "gr_match.h"
#include "gr_solver.h"
#include "sonora/analyze/tonematch_report.h"

namespace sonora::analyze::guitar_rebuild {

struct PipelineOptions {
    IsolateMode isolate = IsolateMode::Hpss;
    SolveOptions solve;
    MatchSettings match;              // tolerance, phase, passes, cancel
    double excerpt_seconds = 12.0;    // the part of the bounce the loops work on
};

struct PipelineResult {
    api::RebuildProposal proposal;    // render left empty; write_render fills it
    spectral_match::GainCurve gain;
    spectral_match::Phase phase = spectral_match::Phase::Minimum;
    StereoBuffer matched;             // the whole bounce through the filter (layers are the engine's)
    std::size_t clamped_bins = 0;
    std::vector<spectral_match::CappedLine> capped;           // asked past -24..+12 dB (owner, 2026-12-15)
    std::vector<std::pair<double, double>> floor_runs;        // left flat: no signal to match there
    std::string verdict;              // rebuild_within_tolerance's reason when it is not met
};

// `bounce` and the reference are 48 kHz stereo. False with `error` for a
// failure; true with `cancelled` set when the flag went up.
bool run_guitar_rebuild(const StereoBuffer& reference_region, const StereoBuffer& bounce, const PipelineOptions& opt,
                        PipelineResult& out, bool& cancelled, std::string& error);

}  // namespace sonora::analyze::guitar_rebuild
