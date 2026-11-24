// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the "From reference..." panel needs from the outside, as one interface
// (planning/plans/ai.reference_fx_analysis.md sections 1 and 6): run the
// reference analysis on a local file, poll it, cancel it, and register the
// result with the engine as the style `refx:<tag>` (ADR-0346). The panel never
// reads audio and never sends any: the file stays on this machine, the
// analyzer is a child process, and what crosses is the report `sonora.refx/1`
// (numbers only, ADR-0339) as JSON text.
//
// Production binding (documented in the PR, built by the engine slice): the
// analyzer side is `sonora-analyze reference-fx <path> --out <report>` run as
// a child process the way ui/tone_match runs tonematch; register_style sends
// the report to the engine tool that calls RefStyleStore::put. Until it
// exists the shell holds an UnavailableRefxSource and the panel says why.
#pragma once

#include <string>

namespace sonora::ui {

struct RefxProgress {
    enum class Stage { Starting, Separating, Measuring, Matching };
    Stage stage = Stage::Starting;
    int percent = -1;  // -1: the analyzer has not said; no clock is ever used
};

struct RefxOutcome {
    enum class Kind { Report, Cancelled, Failed };
    Kind kind = Kind::Failed;
    std::string report_json;  // Report only: a `sonora.refx/1` document
    std::string message;      // Failed: the analyzer's first message line
};

class RefxSource {
public:
    virtual ~RefxSource() = default;
    // False, with `why`, when this build cannot analyse (no analyzer binary,
    // no separator model, engine without the tool).
    virtual bool available(std::string& why) const = 0;
    // False, with `error`, when the run could not be started (a missing or
    // unreadable file, a format the analyzer does not read).
    virtual bool start(const std::string& path, std::string& error) = 0;
    // The next start() analyses a lossy download (ADR-0350), graded as such.
    virtual void set_online(bool) {}
    // Never blocks. Fills `progress`; true once ended, with `out` set.
    virtual bool poll(RefxProgress& progress, RefxOutcome& out) = 0;
    // The run then ends with Cancelled.
    virtual void cancel() = 0;
    // Registers the report as a style; `tag` is the id suffix on success
    // (api::is_refx_style_id("refx:" + tag)), `error` the engine's refusal.
    virtual bool register_style(const std::string& report_json, std::string& tag,
                                std::string& error) = 0;
};

// The honest default while nothing is bound: every action says why not.
class UnavailableRefxSource final : public RefxSource {
public:
    bool available(std::string& why) const override {
        why = "The reference analysis is not installed in this build.";
        return false;
    }
    bool start(const std::string&, std::string& error) override {
        error = "The reference analysis is not installed in this build.";
        return false;
    }
    bool poll(RefxProgress&, RefxOutcome& out) override {
        out.kind = RefxOutcome::Kind::Failed;
        out.message = "The reference analysis is not installed in this build.";
        return true;
    }
    void cancel() override {}
    bool register_style(const std::string&, std::string&, std::string& error) override {
        error = "The reference analysis is not installed in this build.";
        return false;
    }
};

}  // namespace sonora::ui
