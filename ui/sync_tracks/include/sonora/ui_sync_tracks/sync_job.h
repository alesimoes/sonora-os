// SPDX-License-Identifier: GPL-3.0-or-later
//
// Running `sonora-analyze sync-tracks` (ADR-0353) from the window, the way
// ui/vocal_glue runs its pass: a separate process, never the audio thread
// and never a call that blocks the interface. start() spawns it, poll() is
// called from the interface's timer, and the analyzer's own step count is
// the progress (no wall clock).
//
// Exit codes (ADR-0046): 0 report written, 1 failed (message on stderr), 2
// usage, 130 cancelled.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "sonora/analyze/sync_tracks_report.h"

namespace sonora::ui_sync_tracks {

struct SyncJobRequest {
    std::string session_path;            // the session folder or file
    std::string reference = "auto";      // "auto", "grid" or a track id
    std::vector<std::uint64_t> tracks;   // empty: every audio track
};

struct SyncJobProgress {
    bool known = false;
    int step = 0;
    int steps = 0;
};

struct SyncJobOutcome {
    enum class Kind { Done, Cancelled, Interrupted, Failed };
    Kind kind = Kind::Failed;
    analyze::SyncReport report;
    std::string message;
};

std::vector<std::string> sync_job_args(const SyncJobRequest& r, const std::string& report_path);

// "sync-tracks: step N of M".
bool parse_sync_progress(const std::string& line, int& step, int& steps);

class SyncJobRunner {
public:
    virtual ~SyncJobRunner() = default;
    virtual bool start(const SyncJobRequest& request, std::string& error) = 0;
    // Never blocks; true once the job has ended, with `out` set.
    virtual bool poll(SyncJobProgress& progress, SyncJobOutcome& out) = 0;
    virtual void cancel() = 0;
};

// `exe` empty: env SONORA_ANALYZE_EXE, else next to the running binary.
std::unique_ptr<SyncJobRunner> make_sync_process_runner(const std::string& exe, std::string& why);

}  // namespace sonora::ui_sync_tracks
