// SPDX-License-Identifier: GPL-3.0-or-later
//
// Running `sonora-analyze tonematch-drum` (ADR-0325 section 5) from the
// window, the way ToneMatchRunner runs the guitar pass: a separate process,
// never the audio thread and never a call that blocks the interface. start()
// spawns it and returns; poll() is called from the interface's timer, reads
// the progress lines the analyzer prints on stdout (one JSON object per line,
// ADR-0323's schema) and, once it has ended, the report.
//
// Beside the report the analyzer leaves two files the window reads (a
// convention proposed here, for the D1d slice to honour):
//   <report dir>/plugin_state.json   ADR-0325 section 3, the fitted Shape
//                                    values and the Timbre asset;
//   <report dir>/native_chain.json   the ADR-0311 chain (ChainProposal) the
//                                    baseline found, for "Apply native chain".
// A report without the state file is a failed run, never a half result.
//
// Exit codes (ADR-0046): 0 report written (Not reached included), 1 the pass
// failed (a message on stderr; "too few clean hits" says so), 2 usage, 130
// cancelled.
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "sonora/analyze/chain_proposal.h"
#include "sonora/analyze/hit_features.h"
#include "sonora/analyze/tonematch_drum.h"
#include "sonora/analyze/tonematch_report.h"
#include "sonora/tonematch_drum/plugin_state.h"

namespace sonora::ui_tone_match {

// auto: the analyzer's detector chooses the case.
enum class DrumCase { Auto, Capture, Isolated, Mix };

const char* drum_case_arg(DrumCase c) noexcept;

struct DrumRequest {
    std::string reference_path;
    std::string track_path;   // the owner's audio file
    std::string print_path;   // case C only
    analyze::InstrumentClass cls = analyze::InstrumentClass::Kick;
    DrumCase mode = DrumCase::Auto;
    analyze::IsolateMode isolate = analyze::IsolateMode::Hpss;  // Hpss | Ml | None (not used)
    double region_start_s = 0.0, region_end_s = 0.0;  // in the reference
    double source_start_s = 0.0, source_end_s = 0.0;  // in the track's file
    bool good_enough = true;
    // The hit set the owner edited, when he excluded a hit: written by the
    // window as a hit map (hit_features.h) and passed with --hits.
    std::string hits_path;
    std::string session_dir;
};

struct DrumRunProgress {
    bool known = false;  // false until the analyzer has said anything
    analyze::TrainerProgress line;
};

struct DrumRunOutcome {
    enum class Kind { Report, Cancelled, Interrupted, Failed };
    Kind kind = Kind::Failed;
    analyze::TonematchDrumReport report;                 // Kind::Report only
    std::optional<tonematch_drum::PluginState> state;    // Kind::Report only
    std::optional<analyze::ChainProposal> native_chain;  // the baseline, when it wrote one
    std::string message;                                 // Failed: the analyzer's first message line
};

// The argv after the program (spec section 3, plan 1.3):
//   tonematch-drum <ref> --class c --region S:E --track t --track-region S:E
//   [--print p] --mode m --isolate i --budget fast --good-enough on|off
//   [--hits h] --session DIR --out <report>
// Voice is never asked for here (ADR-0327: it is reserved).
std::vector<std::string> tonematch_drum_args(const DrumRequest& r, const std::string& report_path);

class DrumRunner {
public:
    virtual ~DrumRunner() = default;
    // False with `error` when the pass could not be started.
    virtual bool start(const DrumRequest& request, std::string& error) = 0;
    // Never blocks. Fills `progress` with what is known and returns true once
    // the run has ended, with `out` set.
    virtual bool poll(DrumRunProgress& progress, DrumRunOutcome& out) = 0;
    // Asks the analyzer to stop; poll() then ends with Cancelled.
    virtual void cancel() = 0;
};

// Reads the report and the two sibling files of `report_path` (see above).
// Kind::Report, or Kind::Failed with a message.
DrumRunOutcome read_drum_outcome(const std::string& report_path);

// The production runner. `exe` empty: env SONORA_ANALYZE_EXE, else next to the
// running binary; it must exist (else null, with `why`).
std::unique_ptr<DrumRunner> make_drum_process_runner(const std::string& exe, std::string& why);

// A runner that plays a script (tests and the fake engine).
class FakeDrumRunner final : public DrumRunner {
public:
    bool start(const DrumRequest& r, std::string& error) override {
        last_request = r;
        ++starts;
        if (!start_error.empty()) {
            error = start_error;
            return false;
        }
        cancelled = false;
        return true;
    }
    bool poll(DrumRunProgress& progress, DrumRunOutcome& out) override {
        if (!steps.empty()) {
            progress = steps.front();
            steps.erase(steps.begin());
            return false;
        }
        out = outcome;
        if (cancelled) out.kind = DrumRunOutcome::Kind::Cancelled;
        return true;
    }
    void cancel() override { cancelled = true; }

    std::string start_error;
    std::vector<DrumRunProgress> steps;  // one per poll, then the outcome
    DrumRunOutcome outcome;
    DrumRequest last_request;
    int starts = 0;
    bool cancelled = false;
};

}  // namespace sonora::ui_tone_match
