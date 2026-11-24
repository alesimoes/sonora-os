// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_tone_match/neural_runner.h"

#include <cstdio>
#include <filesystem>

#include "sonora/platform/process.h"
#include "sonora/ui_tone_match/runner_support.h"

namespace sonora::ui_tone_match {

namespace fs = std::filesystem;

std::vector<std::string> neural_args(const NeuralRequest& r, const std::string& report_path) {
    char region[64];
    std::snprintf(region, sizeof region, "%.3f:%.3f", r.region_start_s, r.region_end_s);
    const bool capture = r.mode == NeuralMode::Capture && !r.mode_auto;
    std::vector<std::string> a{"tonematch-neural", r.reference_path, "--region", region, "--di",
                               capture ? r.dry_path : r.di_path};
    if (!r.dry_path.empty()) {
        a.push_back("--dry");
        a.push_back(r.dry_path);
    }
    const char* mode = r.mode_auto ? "auto" : (r.mode == NeuralMode::Capture ? "capture"
                                                : r.mode == NeuralMode::Isolated ? "isolated" : "mix");
    a.insert(a.end(), {"--mode", mode, "--budget", r.budget == Budget::Fast ? "fast" : "best", "--good-enough",
                       r.good_enough ? "on" : "off", "--session", r.session_dir, "--out", report_path});
    return a;
}

namespace {

class ProcessNeuralRunner final : public NeuralRunner {
public:
    explicit ProcessNeuralRunner(std::string exe)
        : exe_(std::move(exe)),
          report_(scratch_path("neural-report", ".json")),
          err_(scratch_path("neural-err", ".txt")),
          out_(scratch_path("neural-out", ".txt")),
          tail_(out_) {}

    ~ProcessNeuralRunner() override {
        child_.reset();  // ends a child still running before its files go
        std::error_code ec;
        fs::remove(report_, ec);
        fs::remove(err_, ec);
        fs::remove(out_, ec);
    }

    bool start(const NeuralRequest& r, std::string& error) override {
        std::vector<std::string> argv{exe_};
        for (auto& a : neural_args(r, report_)) argv.push_back(std::move(a));
        platform::ChildProcess::Options opt;
        opt.stdout_path = out_;
        opt.stderr_path = err_;
        opt.own_group = true;
        std::string spawn_error;
        child_ = platform::ChildProcess::spawn(argv, opt, spawn_error);
        if (!child_) {
            error = "could not start the analyzer: " + spawn_error;
            return false;
        }
        cancelled_ = false;
        progress_ = {};
        tail_.reset();
        return true;
    }

    bool poll(NeuralProgress& progress, NeuralOutcome& out) override {
        if (!child_) {
            out.kind = NeuralOutcome::Kind::Failed;
            out.message = "no fit is running";
            return true;
        }
        read_progress();
        progress = progress_;
        if (child_->running()) return false;
        read_progress();
        progress = progress_;
        out = finish();
        child_.reset();
        return true;
    }

    void cancel() override {
        cancelled_ = true;
        if (child_) child_->terminate();
    }

private:
    // A line that is not a progress line (a log line, a refused one) is
    // ignored: the schema is the only thing the window trusts.
    void read_progress() {
        std::vector<std::string> lines;
        tail_.read(lines);
        for (const std::string& l : lines) {
            analyze::TrainerProgress p;
            if (!analyze::parse_progress_line(l, p).empty()) continue;
            progress_.known = true;
            progress_.last = std::move(p);
        }
    }

    NeuralOutcome finish() {
        NeuralOutcome o;
        const bool signalled = !child_->exited_normally();
        const int code = signalled ? -1 : child_->exit_code();
        if (signalled || code == 130) {
            // The signal we sent is a cancel; any other is a trainer that died.
            o.kind = (cancelled_ || code == 130) ? NeuralOutcome::Kind::Cancelled : NeuralOutcome::Kind::Interrupted;
            if (o.kind == NeuralOutcome::Kind::Cancelled) read_report(o);
            return o;
        }
        if (code == 0) return report_outcome();
        if (code == 1 || code == 2) {
            o.kind = NeuralOutcome::Kind::Failed;
            o.message = first_text_line(read_whole_file(err_));
            if (o.message.empty()) o.message = code == 2 ? "the analyzer was called wrongly" : "the fit failed";
            return o;
        }
        o.kind = NeuralOutcome::Kind::Interrupted;
        return o;
    }

    // True when a report was read; a missing or refused one leaves `o` alone.
    bool read_report(NeuralOutcome& o) {
        const std::string text = read_whole_file(report_);
        if (text.empty()) return false;
        analyze::TonematchNeuralReport r;
        if (!analyze::parse_neural_report(text, r).empty()) return false;
        o.report = std::move(r);
        o.has_report = true;
        return true;
    }

    NeuralOutcome report_outcome() {
        NeuralOutcome o;
        if (read_whole_file(report_).empty()) {
            o.kind = NeuralOutcome::Kind::Interrupted;
            return o;
        }
        if (!read_report(o)) {
            o.kind = NeuralOutcome::Kind::Failed;
            o.message = "the analyzer's report could not be read";
            return o;
        }
        o.kind = NeuralOutcome::Kind::Report;
        return o;
    }

    std::string exe_, report_, err_, out_;
    TailReader tail_;
    std::unique_ptr<platform::ChildProcess> child_;
    bool cancelled_ = false;
    NeuralProgress progress_;
};

}  // namespace

std::unique_ptr<NeuralRunner> make_neural_process_runner(const std::string& exe, std::string& why) {
    const std::string path = resolve_analyzer(exe);
    std::error_code ec;
    if (path.empty() || !fs::exists(path, ec)) {
        why = "the analyzer (sonora-analyze) was not found" + (path.empty() ? std::string() : ": " + path);
        return nullptr;
    }
    return std::make_unique<ProcessNeuralRunner>(path);
}

}  // namespace sonora::ui_tone_match
