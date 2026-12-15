// SPDX-License-Identifier: GPL-3.0-or-later
//
// The analysis seam (ADR-0379): the window asks for an analysis and polls for
// the answer; whatever runs behind it (`sonora-analyze guitar-rebuild` as a
// child process) is not this module's business, so the tests use a fake. It
// never blocks the interface and never touches the audio thread: start()
// returns at once, poll() is called from the interface's timer.
//
// The outcome carries the proposal as the analyser wrote it (JSON,
// schema sonora.guitar_rebuild/2); the model decodes it and shows what the
// decoder says when it refuses.
#pragma once

#include <string>

namespace sonora::ui_guitar_rebuild {

struct RebuildRequest {
    std::string bus_id;      // the session's guitar bus, as decimal text
    std::string bus_name;
    std::string reference_path;
    double region_start_s = 0.0;
    double region_end_s = 0.0;
    double tolerance_db = 1.5;   // the user's, kMin..kMaxRebuildToleranceDb
    std::string phase = "minimum";   // the match filter's: minimum (default) or linear
};

struct RunProgress {
    int step = 0;   // 1 to 4
    // The closed-loop match reports each pass (ADR-0379 amendment pending):
    // iteration N and what is left, in dB rms over the curve. 0: none yet.
    int iteration = 0;
    bool has_residual = false;
    double residual_db = 0.0;
};

struct RunOutcome {
    enum class Kind { Proposal, Cancelled, Interrupted, Failed, ReferenceUnreadable, RegionSilent };
    Kind kind = Kind::Failed;
    std::string proposal_json;
    std::string message;   // Failed: the analyser's first message line
};

class RebuildRunner {
public:
    virtual ~RebuildRunner() = default;
    virtual bool start(const RebuildRequest& request, std::string& error) = 0;
    // Never blocks; true once the run has ended, with `out` set.
    virtual bool poll(RunProgress& progress, RunOutcome& out) = 0;
    virtual void cancel() = 0;
};

}  // namespace sonora::ui_guitar_rebuild
