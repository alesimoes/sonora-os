// SPDX-License-Identifier: GPL-3.0-or-later
//
// Running `sonora-analyze master` (ADR-0318) from the window, the way
// ui/tone_match runs `sonora-analyze tonematch`: a separate process, never
// the audio thread and never a call that blocks the interface. start()
// spawns it and returns; poll() is called from the interface's timer, reads
// the progress it has written and, once it has ended, the report. The window
// holds no wall clock: the evaluation count is the only progress.
//
// Exit codes (ADR-0046): 0 report written (red verdicts included: an honest
// failure is a result), 1 failed (a message on stderr), 2 usage, 130
// cancelled.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "sonora/analyze/master_report.h"

namespace sonora::ui_master {

struct MasterRequest {
    std::string mix_path;
    analyze::LoudnessTarget target;
    std::string curve_path;  // empty: the Sonora curve
    std::string low_end;     // curve, keep or more; empty: the analyzer's default
    bool have_region = false;
    double region_start_s = 0.0;
    double region_end_s = 0.0;
    bool quick = false;  // the 40-render budget
};

struct RunProgress {
    bool known = false;  // false until the analyzer has said anything
    int evaluation = 0;
    int budget = 0;
};

struct RunOutcome {
    enum class Kind { Report, Cancelled, Interrupted, Failed };
    Kind kind = Kind::Failed;
    analyze::MasterReport report;  // Kind::Report only
    std::string message;           // Failed: the analyzer's first message line
};

// The argv after the program: master <mix> --destination D --target-lufs N
// --ceiling N [--curve ref] [--low-end W] [--region S:E] [--quick] --out <report>.
std::vector<std::string> master_args(const MasterRequest& r, const std::string& report_path);

// One progress line of the analyzer's stderr: "master: evaluation N of M,
// best cost C". Anything else is not progress and is ignored.
bool parse_progress_line(const std::string& line, int& evaluation, int& budget);

class MasterRunner {
public:
    virtual ~MasterRunner() = default;
    // False with `error` when the pass could not be started.
    virtual bool start(const MasterRequest& request, std::string& error) = 0;
    // Never blocks. Fills `progress` with what is known and returns true once
    // the run has ended, with `out` set.
    virtual bool poll(RunProgress& progress, RunOutcome& out) = 0;
    // Asks the analyzer to stop; poll() then ends with Cancelled.
    virtual void cancel() = 0;
};

// The production runner. `exe` empty: env SONORA_ANALYZE_EXE, else next to
// the running binary; it must exist (else null, with `why`). Scratch files
// (report, stderr) are unique in the temp dir and removed with the runner,
// also after Stop and after a failure.
std::unique_ptr<MasterRunner> make_process_runner(const std::string& exe, std::string& why);

}  // namespace sonora::ui_master
