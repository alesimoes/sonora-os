// SPDX-License-Identifier: GPL-3.0-or-later
//
// The trainer as a child process (tonematch-neural, ADR-0323 §5): this edge
// file is the only one that touches fork, pipes and signals, so the analysis
// library stays free of them and tests substitute a script or a fake.
#pragma once

#include <string>

#include "trainer_runner.h"

namespace sonora::analyze::app {

// SONORA_TRAIN_SH names the trainer's script; else tools/train.sh under the
// directory the command was started in (the repository root, where the
// launcher runs it). The script is run as `<script> tonematch --job <file>`.
std::string default_trainer_script();

// tools/train.sh's exit status when what it needs was never set up (no
// virtualenv, neural-render not built): sysexits.h's EX_CONFIG. The run then
// fails with the step that fixes it, not with a bare status.
constexpr int kTrainerNotSetUp = 78;

class PosixTrainerRunner final : public neural::TrainerRunner {
public:
    explicit PosixTrainerRunner(std::string script) : script_(std::move(script)) {}
    bool available(std::string& why) const override;
    // The child's stdout is read line by line; a line that is not a progress
    // line goes to stderr. The child leads its own process group and every
    // signal goes to the group. When `cancel` is set the group gets SIGTERM once
    // (it keeps its best checkpoint and writes its result), and SIGKILL if it
    // is still there after a grace of about ten seconds. Exit 0 is success;
    // after a cancel exit 130 or a signal death is too.
    bool run(const std::string& job_file, const std::atomic<bool>& cancel, neural::ProgressSink& sink,
             std::string& error) override;

private:
    std::string script_;
};

}  // namespace sonora::analyze::app
