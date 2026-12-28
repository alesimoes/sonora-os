// SPDX-License-Identifier: GPL-3.0-or-later
//
// The `sonora-analyze drum-kit` seam (plan dsp.drum_trigger section 3.4): the
// window starts one command and polls for its end; the files it names carry
// the result, so a fake that writes them stands in for the analyser. start()
// returns at once and poll() never blocks.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "sonora/drumkit/hit_doc.h"

namespace sonora::ui_drum_kit {

struct RunOutcome {
    enum class Kind { Done, Cancelled, Failed };
    Kind kind = Kind::Failed;
    std::string message;  // Failed: the analyser's first message line
};

class KitRunner {
public:
    virtual ~KitRunner() = default;
    // `args` follow the program name.
    virtual bool start(const std::vector<std::string>& args, std::string& error) = 0;
    // Never blocks; true once the run has ended, with `out` set.
    virtual bool poll(RunOutcome& out) = 0;
    virtual void cancel() = 0;
};

// Ends each run after `polls` polls with `outcome`; `on_start` writes the
// files a real run would.
class FakeKitRunner final : public KitRunner {
public:
    std::function<void(const std::vector<std::string>&)> on_start;
    RunOutcome outcome{RunOutcome::Kind::Done, {}};
    std::vector<std::string> last;
    int polls = 1, started = 0;

    bool start(const std::vector<std::string>& args, std::string&) override {
        last = args;
        ++started;
        left_ = polls;
        cancelled_ = false;
        if (on_start) on_start(args);
        return true;
    }
    bool poll(RunOutcome& out) override {
        if (cancelled_) {
            out = {RunOutcome::Kind::Cancelled, {}};
            return true;
        }
        if (--left_ > 0) return false;
        out = outcome;
        return true;
    }
    void cancel() override { cancelled_ = true; }

private:
    int left_ = 0;
    bool cancelled_ = false;
};

struct AnalyzeRequest {
    std::string audio;
    drumkit::SourceKind kind = drumkit::SourceKind::Mix;
    double from_s = 0.0, to_s = 0.0;  // to_s <= from_s: the whole file
    std::string work_dir, out;
};

std::vector<std::string> analyze_args(const AnalyzeRequest& r);
// `id` is a hit id, "composite-kick" or "composite-snare".
std::vector<std::string> audition_args(const std::string& hits, const std::string& id, const std::string& out);
std::vector<std::string> build_args(const std::string& hits, const std::string& name, const std::string& out);

}  // namespace sonora::ui_drum_kit
