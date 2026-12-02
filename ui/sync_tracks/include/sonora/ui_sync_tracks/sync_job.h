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
    // Natural is the default preset (owner, 2026-12-01). Always passed, so
    // the window's choice never depends on the analyzer's own default.
    double tolerance_ms = 5.0;           // 0..30
    double strength = 1.0;               // 0..1
    double scan_ms = 80.0;               // 20..150, --scan
    double max_lag_ms = 120.0;           // 20..120, --max-lag
    std::vector<std::uint64_t> keep_feel;  // tracks whose groove is kept
    // Phase 2 (design 18): off unless the operator switched "Align drums" on.
    bool align_drums = false;                // --align-drums
    std::string kit_preset = "minimal";      // --kit-preset minimal|natural|tight
    std::vector<std::uint64_t> kit;          // --kit, only once the list is confirmed
    bool write_tempo_map = false;            // --write-tempo-map: target the map's beats
};

// Fixed-point text independent of the process locale (Qt sets LC_NUMERIC
// from the environment; a decimal comma would make the analyzer refuse).
std::string sync_decimal(double v, int decimals);

struct SyncJobProgress {
    bool known = false;
    int step = 0;
    int steps = 0;
    bool drums = false;  // the drum scan's "drums N of M", a phase of its own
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
