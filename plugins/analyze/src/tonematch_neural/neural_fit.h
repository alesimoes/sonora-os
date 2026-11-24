// SPDX-License-Identifier: GPL-3.0-or-later
//
// The neural Tone Match fit from decoded audio to a report (ADR-0324 §2):
// the ADR-0309 chain search is the baseline, teacher and fallback; the
// trainer (an external process) fits a network, which is verified through the
// shipped C++ kernels, kept only if it scores better than the chain, and
// stored in the session with its card. The command (app/cmd_tonematch_neural)
// does files, arguments and exit codes around it; tests drive it with
// synthetic buffers and a fake trainer. Offline only; allocates.
#pragma once

#include <atomic>
#include <string>
#include <vector>

#include "sonora/analyze/tone_search.h"
#include "sonora/analyze/tonematch_neural.h"
#include "trainer_runner.h"

namespace sonora::analyze::neural {

enum class FitBudget { Fast, Best };

struct FitInput {
    sonora::tonematch::Mode mode = sonora::tonematch::Mode::Isolated;  // resolved, never "auto"
    MonoBuffer reference;  // the region, already isolated (capture: the wet region)
    MonoBuffer di;         // the DI the baseline is fitted on (capture: the aligned dry)
    // Capture only: `di` aligned sample for sample with `reference`.
    bool has_pair = false;
    std::string reference_sha256;  // of the reference file's bytes; never its name
    std::string di_take_id;
    float region_start_s = 0.0f;
    float region_end_s = 0.0f;
    std::string separator_id;       // mix only
    std::string separator_licence;  // mix only
    FitBudget budget = FitBudget::Fast;
    bool good_enough = true;
    int search_budget = kSearchBudget;  // CMA-ES evaluations of the baseline
    bool quick = false;
    bool captures_installed = false;
    std::string session_dir;  // assets are written here, and only for a kept network
    std::string work_dir;     // fresh, writable; holds the job and the trainer's output
};

struct FitDeps {
    ChainRenderer& renderer;
    ToneSearcher& searcher;
    TrainerRunner& trainer;
    ProgressSink& sink;
    const std::atomic<bool>& cancel;
};

enum class FitStatus { Done, Cancelled, Failed };

struct FitOutcome {
    TonematchNeuralReport report;
    bool has_report = false;  // Cancelled before a baseline: none
    std::vector<std::string> notes;  // for the operator on stderr: trainer failed, eco dropped...
    std::string error;               // Failed
};

FitStatus run_neural_fit(const FitInput& in, FitDeps& deps, FitOutcome& out);

}  // namespace sonora::analyze::neural
