// SPDX-License-Identifier: GPL-3.0-or-later
//
// Running `sonora-analyze mixbalance` (ADR-0315 section 5) from the window,
// the way ui/tone_match runs `tonematch`: a separate process, never the audio
// thread and never a call that blocks the interface. start() spawns it and
// returns; poll() is called from the interface's timer, reads the progress
// the analyzer wrote on stderr and, once it has ended, the report.
//
// The analyzer reads each track's pre-fader render from a manifest, so a
// TrackRenderer (the engine's offline bounce, behind a seam) comes first.
// Exit codes (ADR-0046): 0 report written, 1 failed (a message on stderr),
// 2 usage, 130 cancelled.
#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "sonora/analyze/mix_balance_report.h"

namespace sonora::ui_mix_balance {

struct ManifestEntry {
    std::string id;  // the session track's id as decimal text
    std::string file;
    std::string name;
    std::string role = "other";  // "other": the analyser reads the role from the track's name
    bool leader = false;
    double gain_db = 0.0;  // fader and bus faders, applied to the pre-fader render
    std::string bus;       // the sub-bus it feeds; empty: the Master. No cut within one.
};

struct MixRequest {
    std::vector<ManifestEntry> tracks;
    std::string target = "auto";  // a genre word; ignored with a reference
    std::string reference_path;
    bool have_region = false;
    double region_start_s = 0.0;
    double region_end_s = 0.0;
};

struct RunProgress {
    bool known = false;
    int step = 0;  // the analyzer reports a step count and no cap: no bar, no ETA
};

struct RunOutcome {
    enum class Kind { Report, Cancelled, Interrupted, Failed };
    Kind kind = Kind::Failed;
    analyze::MixBalanceReport report;
    std::string message;  // Failed: the analyzer's first message line
};

// The manifest document the analyzer reads (mb_manifest.h): strict JSON.
std::string manifest_json(const MixRequest& r);

// The argv after the program: mixbalance --tracks <m> (--target G |
// --reference F) [--region S:E] --out <report>.
std::vector<std::string> mixbalance_args(const MixRequest& r, const std::string& manifest_path,
                                         const std::string& report_path);

// "mixbalance: step N, summed residual X". Anything else is not progress.
bool parse_progress_line(const std::string& line, int& step);

class MixRunner {
public:
    virtual ~MixRunner() = default;
    virtual bool start(const MixRequest& request, std::string& error) = 0;
    // Never blocks; true once the run has ended, with `out` set.
    virtual bool poll(RunProgress& progress, RunOutcome& out) = 0;
    virtual void cancel() = 0;
};

// `exe` empty: env SONORA_ANALYZE_EXE, else next to the running binary; it
// must exist (else null, with `why`). Scratch files are unique and removed
// with the runner.
std::unique_ptr<MixRunner> make_process_runner(const std::string& exe, std::string& why);

// Renders every selected track's pre-fader output offline to a file each.
class TrackRenderer {
public:
    enum class Status { Running, Done, Failed, Cancelled };
    virtual ~TrackRenderer() = default;
    virtual bool start(const std::vector<std::string>& track_ids, std::string& error) = 0;
    // Never blocks. Done: `files` maps track id to its rendered file.
    virtual Status poll(std::map<std::string, std::string>& files, std::string& error) = 0;
    virtual void cancel() = 0;
    // `done` tracks rendered of `total`; both 0 when it cannot say.
    virtual void progress(int& done, int& total) const { done = total = 0; }
};

}  // namespace sonora::ui_mix_balance
