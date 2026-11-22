// SPDX-License-Identifier: GPL-3.0-or-later
//
// Running `sonora-analyze tonematch-neural` (ADR-0323 section 5) from the
// window, the way the chain search runs: a separate process, never the audio
// thread and never a call that blocks the interface. start() spawns it and
// returns; poll() runs from the interface's timer, reads the progress lines
// the analyzer has printed on stdout (schema sonora.tonematch.progress/1) and,
// once it has ended, its report. The window holds no clock: `eta_s` is the
// trainer's.
//
// Exit codes (ADR-0046): 0 report written (Not reached included), 1 the pass
// failed (a message on stderr), 2 usage, 130 cancelled. A cancelled run may
// still have written a report (the best model so far when it beats the
// baseline); it is read and offered, never applied by itself.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "sonora/analyze/tonematch_neural.h"
#include "sonora/ui_tone_match/neural_view.h"

namespace sonora::ui_tone_match {

struct NeuralRequest {
    std::string reference_path;
    std::string di_path;   // Isolated and Mix: the owner's DI
    std::string dry_path;  // Capture: the dry of the same take
    double region_start_s = 0.0;
    double region_end_s = 0.0;
    NeuralMode mode = NeuralMode::Isolated;
    bool mode_auto = false;  // let the analyzer's detector choose
    Budget budget = Budget::Fast;
    bool good_enough = true;
    std::string session_dir;  // where the model and its card are written
};

// The argv after the program. Capture sends the dry as both `--di` and
// `--dry`: the file is the pair's input and the warm start's source.
std::vector<std::string> neural_args(const NeuralRequest& r, const std::string& report_path);

struct NeuralProgress {
    bool known = false;
    analyze::TrainerProgress last;
};

struct NeuralOutcome {
    enum class Kind { Report, Cancelled, Interrupted, Failed };
    Kind kind = Kind::Failed;
    bool has_report = false;  // Report always; Cancelled when the analyzer wrote one
    analyze::TonematchNeuralReport report;
    std::string message;  // Failed: the analyzer's first message line
};

class NeuralRunner {
public:
    virtual ~NeuralRunner() = default;
    // False with `error` when the pass could not be started.
    virtual bool start(const NeuralRequest& request, std::string& error) = 0;
    // Never blocks. Fills `progress` with the last line read and returns true
    // once the run has ended, with `out` set.
    virtual bool poll(NeuralProgress& progress, NeuralOutcome& out) = 0;
    // Sends SIGTERM; poll() then ends with Cancelled.
    virtual void cancel() = 0;
};

// The production runner (see resolve_analyzer); null with `why` when the
// analyzer is not there. Scratch files are removed with the runner.
std::unique_ptr<NeuralRunner> make_neural_process_runner(const std::string& exe, std::string& why);

}  // namespace sonora::ui_tone_match
