// SPDX-License-Identifier: GPL-3.0-or-later
//
// Running `sonora-analyze tonematch-drum` (ADR-0325, ADR-0326) from the
// window: a separate process, never the audio thread and never a call that
// blocks the interface. start() spawns it; poll() runs from the interface's
// timer, reads the progress lines on stderr (schema sonora.tonematch.progress/1,
// phase baseline) and, once the process has ended, the report plus the three
// files the command writes under its --session DIR (drum_chain.json and the
// two hit maps).
//
// The session DIR is a scratch directory the runner owns and removes: the
// baseline's outputs are for the window, nothing is left in the session.
// Exit codes (ADR-0046): 0 report written, 1 failed (message on stderr), 2
// usage, 130 cancelled.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "sonora/analyze/chain_proposal.h"
#include "sonora/analyze/hit_features.h"
#include "sonora/analyze/tonematch_drum.h"
#include "sonora/analyze/tonematch_report.h"

namespace sonora::ui_tone_match {

struct DrumRequest {
    std::string reference_path;
    std::string track_path;  // the owner's kick or snare track (a file)
    double region_start_s = 0.0;
    double region_end_s = 0.0;
    analyze::InstrumentClass cls = analyze::InstrumentClass::Kick;
    analyze::IsolateMode isolate = analyze::IsolateMode::Hpss;
    bool force_mix = false;       // "This is a mix"; else the analyzer detects
    bool force_isolated = false;  // isolation off: the reference is a clean stem
    analyze::FitBudget budget = analyze::FitBudget::Fast;
    bool good_enough = true;
};

struct DrumProgress {
    bool known = false;
    int evaluation = 0;
    int budget = 0;
    // The search's best residuals so far (the progress line's scores, as a
    // multiple of each tolerance); empty when the line carries none.
    std::vector<analyze::FeatureResidual> best;
};

// What a finished run leaves.
struct DrumResult {
    analyze::TonematchDrumReport report;
    analyze::ChainProposal chain;
    analyze::HitMap owner_hits;
    analyze::HitMap reference_hits;
};

struct DrumOutcome {
    enum class Kind { Report, Cancelled, Interrupted, Failed };
    Kind kind = Kind::Failed;
    DrumResult result;    // Report only
    std::string message;  // Failed: the analyzer's own message
};

// The plugin ids a drum chain may hold (the profile's template).
const std::vector<std::string>& drum_chain_plugins();

// The argv after the program.
std::vector<std::string> drum_args(const DrumRequest& r, const std::string& session_dir,
                                   const std::string& report_path);

// One stderr line: a progress line of the schema, else false. Residual rows
// are the scores named "family.value" (score = distance / tolerance).
bool parse_drum_progress_line(const std::string& line, DrumProgress& out);

// Reads the report and the session files the command wrote. False with
// `error` when any is missing or refused by its own parser: a half result
// is never shown.
bool load_drum_result(const std::string& report_path, const std::string& session_dir, DrumResult& out,
                      std::string& error);

class DrumRunner {
public:
    virtual ~DrumRunner() = default;
    virtual bool start(const DrumRequest& request, std::string& error) = 0;
    // Never blocks. Returns true once the run has ended, with `out` set.
    virtual bool poll(DrumProgress& progress, DrumOutcome& out) = 0;
    virtual void cancel() = 0;
};

// The production runner; null with `why` when the analyzer is not there.
std::unique_ptr<DrumRunner> make_drum_process_runner(const std::string& exe, std::string& why);

}  // namespace sonora::ui_tone_match
