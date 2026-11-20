// SPDX-License-Identifier: GPL-3.0-or-later
//
// Running `sonora-analyze tonematch` (ADR-0309 section 1) from the window,
// the way ui/beat runs `sonora-analyze beat`: a separate process, never the
// audio thread and never a call that blocks the interface. start() spawns
// it and returns; poll() is called from the interface's timer, reads the
// progress it has written and, once it has ended, the report. The window
// holds no wall clock: the evaluation count is the only progress.
//
// Exit codes (ADR-0046): 0 report written, 1 the pass failed (a message on
// stderr), 2 usage, 130 cancelled.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "sonora/analyze/chain_proposal.h"
#include "sonora/analyze/instrument_profile.h"
#include "sonora/analyze/tonematch_report.h"

namespace sonora::ui_tone_match {

struct ToneMatchRequest {
    std::string reference_path;
    std::string di_path;
    double region_start_s = 0.0;
    double region_end_s = 0.0;
    analyze::InstrumentClass cls = analyze::InstrumentClass::Guitar;
    analyze::IsolateMode isolate = analyze::IsolateMode::Hpss;
};

struct RunProgress {
    bool known = false;  // false until the analyzer has said anything
    int evaluation = 0;
    int budget = 0;
    // Best residuals so far, when the analyzer reports them; empty otherwise.
    std::vector<analyze::FeatureResidual> best;
};

struct RunOutcome {
    enum class Kind { Report, Cancelled, Interrupted, Failed };
    Kind kind = Kind::Failed;
    analyze::TonematchReport report;  // Kind::Report only
    std::string message;              // Failed: the analyzer's first message line
};

// The argv after the program: tonematch <ref> --region S:E --di <di>
// --class <c> --isolate <m> --out <report>.
std::vector<std::string> tonematch_args(const ToneMatchRequest& r, const std::string& report_path);

// One progress line of the analyzer's stderr: "evaluation N of M". Anything
// else is not progress and is ignored.
bool parse_progress_line(const std::string& line, int& evaluation, int& budget);

class ToneMatchRunner {
public:
    virtual ~ToneMatchRunner() = default;
    // False with `error` when the pass could not be started.
    virtual bool start(const ToneMatchRequest& request, std::string& error) = 0;
    // Never blocks. Fills `progress` with what is known and returns true
    // once the run has ended, with `out` set.
    virtual bool poll(RunProgress& progress, RunOutcome& out) = 0;
    // Asks the analyzer to stop; poll() then ends with Cancelled.
    virtual void cancel() = 0;
};

// The production runner. `exe` empty: env SONORA_ANALYZE_EXE, else next to
// the running binary; it must exist (else null, with `why`). Scratch files
// (report, stderr) are unique in the temp dir and removed with the runner.
std::unique_ptr<ToneMatchRunner> make_process_runner(const std::string& exe, std::string& why);

}  // namespace sonora::ui_tone_match
