// SPDX-License-Identifier: GPL-3.0-or-later
//
// Running `sonora-analyze vocalglue` (ADR-0312, ADR-0313) from the window,
// the way ui/tone_match runs `sonora-analyze tonematch`: a separate process,
// never the audio thread and never a call that blocks the interface. start()
// spawns it and returns; poll() is called from the interface's timer, reads
// the progress the analyzer has written and, once it has ended, its report.
// The window holds no wall clock: the analyzer's own count is the progress.
//
// Three jobs share one runner: DetectKey (`harmony --detect-key`), Harmony
// (`harmony --spec`, one file per voice and a preview) and Seat. The jobs
// never write the lead's file: the analyzer refuses a destination that is
// the vocal.
//
// Exit codes (ADR-0046): 0 report written, 1 the pass failed (a message on
// stderr), 2 usage, 130 cancelled.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "sonora/analyze/harmony_spec.h"
#include "sonora/analyze/vocal_glue_report.h"

namespace sonora::ui_vocal_glue {

struct KeyDetection {
    analyze::KeyEstimate key;
    bool needs_confirmation = false;  // the analyzer's own flag: confidence below 0.5
};

struct JobRequest {
    enum class Kind { DetectKey, Harmony, Seat };
    Kind kind = Kind::Harmony;

    // DetectKey and Harmony: the lead's file and the mix (both read only).
    std::string vocal_path;
    std::string mix_path;
    // Harmony.
    analyze::HarmonySpec spec;
    std::string out_dir;
    // Seat: the session folder, the lead's track id (decimal), and an
    // optional reference with its region; `isolate` asks for the local
    // vocal isolation of a vocal-in-a-mix reference.
    std::string session_path;
    std::string track_id;
    std::string reference_path;
    double region_start_s = 0.0;
    double region_end_s = 0.0;
    bool isolate = false;
};

struct JobProgress {
    bool known = false;  // false until the analyzer has said anything
    double fraction = 0.0;  // Harmony, 0..1
    int evaluation = 0;     // Seat
    int budget = 0;
};

struct JobOutcome {
    enum class Kind { Done, Cancelled, Interrupted, Failed };
    Kind kind = Kind::Failed;
    KeyDetection key;                // DetectKey
    analyze::HarmonyReport harmony;  // Harmony
    analyze::SeatReport seat;        // Seat
    std::string message;             // Failed: the analyzer's first message line
};

// The argv after the program. `spec_path` is the harmony spec file (Harmony
// only), `report_path` the --out file.
std::vector<std::string> job_args(const JobRequest& r, const std::string& spec_path,
                                  const std::string& report_path);

// "vocalglue: harmony 40%" -> 0.4; anything else is not progress.
bool parse_harmony_progress(const std::string& line, double& fraction);
// "evaluation N of M".
bool parse_seat_progress(const std::string& line, int& evaluation, int& budget);

// The report of `harmony --detect-key`: {pass: "vocalglue.key", schema, key,
// needs_confirmation}. Strict.
bool parse_key_report(const std::string& text, KeyDetection& out, std::string& error);

// The name of the voice files' stem the analyzer derives from the vocal's
// path: letters, digits, '-' and '_' kept, the rest '_'. The preview is
// `<stem>_harmony_preview.wav` in the job's folder.
std::string harmony_stem(const std::string& vocal_path);
std::string harmony_preview_name(const std::string& vocal_path);

class VocalGlueRunner {
public:
    virtual ~VocalGlueRunner() = default;
    // False with `error` when the job could not be started.
    virtual bool start(const JobRequest& request, std::string& error) = 0;
    // Never blocks. Fills `progress` with what is known and returns true
    // once the job has ended, with `out` set.
    virtual bool poll(JobProgress& progress, JobOutcome& out) = 0;
    // Asks the analyzer to stop; poll() then ends with Cancelled.
    virtual void cancel() = 0;
};

// The production runner. `exe` empty: env SONORA_ANALYZE_EXE, else next to
// the running binary; it must exist (else null, with `why`). Scratch files
// (spec, report, stderr) are unique in the temp dir and removed with the
// runner.
std::unique_ptr<VocalGlueRunner> make_process_runner(const std::string& exe, std::string& why);

}  // namespace sonora::ui_vocal_glue
