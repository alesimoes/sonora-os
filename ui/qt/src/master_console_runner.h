// SPDX-License-Identifier: GPL-3.0-or-later
//
// Running `sonora-analyze master2` (ADR-0389 section 10) for the Master button
// of AS Mastering: a separate process, never the audio thread and never a call
// that blocks the interface. start() spawns it and returns; poll() is called
// from the interface's timer. Exit codes (ADR-0046): 0 report written, 1
// failed (a message on stderr), 2 usage, 130 cancelled.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "sonora/analyze/master2.h"

namespace sonora::ui {

struct MasterConsoleRequest {
    std::string mix_path;
    analyze::master2::Request settings;
};

struct MasterConsoleOutcome {
    enum class Kind { Report, Cancelled, Failed };
    Kind kind = Kind::Failed;
    analyze::master2::ReportView report;
    std::string report_text;  // the report as written, to keep beside the session
    std::string message;      // Failed: why, one line
};

class MasterConsoleRunner {
public:
    virtual ~MasterConsoleRunner() = default;
    virtual bool start(const MasterConsoleRequest& request, std::string& error) = 0;
    // Never blocks; true once the run has ended, with `out` set.
    virtual bool poll(MasterConsoleOutcome& out) = 0;
    virtual void cancel() = 0;
};

// The argv after the program.
std::vector<std::string> master_console_args(const MasterConsoleRequest& r, const std::string& report_path);

// `exe` empty: env SONORA_ANALYZE_EXE, else next to the running binary; it
// must exist (else null, with `why`). Scratch files go with the runner.
std::unique_ptr<MasterConsoleRunner> make_master_console_runner(const std::string& exe, std::string& why);

}  // namespace sonora::ui
