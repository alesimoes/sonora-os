// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AS Guitar Layer analysis and render seam (ADR-0381 §4): the window asks
// for a run and polls for the answer; whatever runs behind it (the guitar
// strip's offline bounce, then `sonora-analyze guitar-layer` as a child
// process) is not this module's business, so the tests use a fake. start_*()
// returns at once and poll() never blocks: the interface's timer calls it.
// Nothing here touches the audio thread.
//
// Both runs answer with a document of schema sonora.guitar_layer/1: analyze
// with the detected notes, render with the edited notes and the render's
// file names filled in.
#pragma once

#include <deque>
#include <string>

namespace sonora::ui_guitar_layer {

struct AnalyzeRequest {
    std::string strip_id;      // the guitar track or bus, as decimal text
    std::string strip_name;
    double threshold = 0.6;
};

struct RenderRequest {
    std::string strip_id;
    std::string document_json;   // the reviewed document
    std::string reference_path;  // empty: none
};

struct LayerProgress {
    int step = 0;   // 1 bouncing the guitar, 2 analysing or rendering
};

struct LayerOutcome {
    enum class Kind { Document, Cancelled, Interrupted, Failed };
    Kind kind = Kind::Failed;
    std::string document_json;
    std::string message;   // Failed: the analyser's first message line
};

class LayerRunner {
public:
    virtual ~LayerRunner() = default;
    virtual bool start_analyze(const AnalyzeRequest& r, std::string& error) = 0;
    virtual bool start_render(const RenderRequest& r, std::string& error) = 0;
    // Never blocks; true once the run has ended, with `out` set.
    virtual bool poll(LayerProgress& progress, LayerOutcome& out) = 0;
    virtual void cancel() = 0;
};

// Answers each run with the next scripted outcome after `polls` polls.
class FakeLayerRunner final : public LayerRunner {
public:
    std::deque<LayerOutcome> outcomes;
    int polls = 1;
    AnalyzeRequest last_analyze;
    RenderRequest last_render;
    int started = 0;
    bool cancelled = false;

    bool start_analyze(const AnalyzeRequest& r, std::string&) override {
        last_analyze = r;
        return begin();
    }
    bool start_render(const RenderRequest& r, std::string&) override {
        last_render = r;
        return begin();
    }
    bool poll(LayerProgress& p, LayerOutcome& out) override {
        p.step = 2;
        if (cancelled) {
            out.kind = LayerOutcome::Kind::Cancelled;
            return true;
        }
        if (--left_ > 0 || outcomes.empty()) return false;
        out = outcomes.front();
        outcomes.pop_front();
        return true;
    }
    void cancel() override { cancelled = true; }

private:
    bool begin() {
        ++started;
        cancelled = false;
        left_ = polls;
        return true;
    }
    int left_ = 0;
};

}  // namespace sonora::ui_guitar_layer
