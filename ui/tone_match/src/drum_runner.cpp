// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_tone_match/drum_runner.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "sonora/analyze/tonematch_json.h"
#include "sonora/platform/process.h"

namespace sonora::ui_tone_match {

namespace fs = std::filesystem;

const char* drum_case_arg(DrumCase c) noexcept {
    switch (c) {
    case DrumCase::Auto: return "auto";
    case DrumCase::Capture: return "capture";
    case DrumCase::Isolated: return "isolated";
    case DrumCase::Mix: return "mix";
    }
    return "auto";
}

namespace {

std::string span(double a, double b) {
    char s[64];
    std::snprintf(s, sizeof s, "%.3f:%.3f", a, b);
    return s;
}

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::string first_line(const std::string& text) {
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line))
        if (line.find_first_not_of(" \t\r") != std::string::npos) {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
            return line;
        }
    return {};
}

// The last complete, valid progress line: a half-written one is skipped.
bool last_progress(const std::string& text, analyze::TrainerProgress& out) {
    std::istringstream in(text);
    std::string line;
    bool any = false;
    while (std::getline(in, line)) {
        analyze::TrainerProgress p;
        if (analyze::parse_progress_line(line, p).empty()) {
            out = std::move(p);
            any = true;
        }
    }
    return any;
}

DrumRunOutcome failed(const std::string& message) {
    DrumRunOutcome o;
    o.kind = DrumRunOutcome::Kind::Failed;
    o.message = message;
    return o;
}

}  // namespace

std::vector<std::string> tonematch_drum_args(const DrumRequest& r, const std::string& report_path) {
    std::vector<std::string> a = {"tonematch-drum",
                                  r.reference_path,
                                  "--class",
                                  analyze::instrument_class_name(r.cls),
                                  "--region",
                                  span(r.region_start_s, r.region_end_s),
                                  "--track",
                                  r.track_path,
                                  "--track-region",
                                  span(r.source_start_s, r.source_end_s)};
    if (!r.print_path.empty()) {
        a.push_back("--print");
        a.push_back(r.print_path);
    }
    a.insert(a.end(), {"--mode", drum_case_arg(r.mode), "--isolate", analyze::isolate_mode_name(r.isolate),
                       "--budget", "fast", "--good-enough", r.good_enough ? "on" : "off"});
    if (!r.hits_path.empty()) {
        a.push_back("--hits");
        a.push_back(r.hits_path);
    }
    if (!r.session_dir.empty()) {
        a.push_back("--session");
        a.push_back(r.session_dir);
    }
    a.push_back("--out");
    a.push_back(report_path);
    return a;
}

DrumRunOutcome read_drum_outcome(const std::string& report_path) {
    const std::string text = read_file(report_path);
    if (text.empty()) {
        DrumRunOutcome o;
        o.kind = DrumRunOutcome::Kind::Interrupted;
        return o;
    }
    DrumRunOutcome o;
    const auto errors = analyze::parse_drum_report(text, o.report);
    if (!errors.empty()) return failed(errors.front());

    const fs::path dir = fs::path(report_path).parent_path();
    const std::string state_text = read_file((dir / "plugin_state.json").string());
    tonematch_drum::PluginState st;
    if (state_text.empty()) return failed("the analyzer wrote a report but no plugin state");
    const auto state_errors = tonematch_drum::parse_state(state_text, st);
    if (!state_errors.empty()) return failed("plugin state: " + state_errors.front());
    o.state = std::move(st);

    const std::string chain_text = read_file((dir / "native_chain.json").string());
    if (!chain_text.empty()) {
        json::Value root;
        analyze::ChainProposal chain;
        std::string error;
        namespace tj = analyze::tonematch_json;
        if (!tj::parse_root(chain_text, root, "native chain", error) ||
            !analyze::parse_chain_proposal(root, {"gate", "eq", "transient", "compressor", "saturator"}, chain,
                                           error))
            return failed(error);
        o.native_chain = std::move(chain);
    }
    o.kind = DrumRunOutcome::Kind::Report;
    return o;
}

namespace {

std::string unique_path(const char* tag, const char* ext) {
    static std::atomic<unsigned> counter{0};
    const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path(ec);
    return (dir / (std::string("sonora-tmdrum-") + tag + "-" + std::to_string(tick) + "-" +
                   std::to_string(counter++) + ext))
        .string();
}

std::string resolve_exe(const std::string& given) {
    if (!given.empty()) return given;
    if (const char* env = std::getenv("SONORA_ANALYZE_EXE"); env && *env) return env;
    const std::string dir = platform::executable_dir();
    if (dir.empty()) return {};
#ifdef _WIN32
    return (fs::path(dir) / "sonora-analyze.exe").string();
#else
    return (fs::path(dir) / "sonora-analyze").string();
#endif
}

class ProcessRunner final : public DrumRunner {
public:
    explicit ProcessRunner(std::string exe) : exe_(std::move(exe)) {
        std::error_code ec;
        // A private directory: the report and its two siblings are read from
        // it and it goes away with the runner.
        dir_ = unique_path("run", "");
        fs::create_directories(dir_, ec);
        report_ = (fs::path(dir_) / "report.json").string();
        err_ = (fs::path(dir_) / "stderr.txt").string();
        out_ = (fs::path(dir_) / "stdout.txt").string();
    }

    ~ProcessRunner() override {
        child_.reset();  // ends a child still running before its files go
        std::error_code ec;
        fs::remove_all(dir_, ec);
    }

    bool start(const DrumRequest& r, std::string& error) override {
        std::vector<std::string> argv{exe_};
        for (auto& a : tonematch_drum_args(r, report_)) argv.push_back(std::move(a));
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
        return true;
    }

    bool poll(DrumRunProgress& progress, DrumRunOutcome& out) override {
        if (!child_) {
            out = failed("no match is running");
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
    void read_progress() {
        analyze::TrainerProgress p;
        if (!last_progress(read_file(out_), p)) return;
        progress_.known = true;
        progress_.line = std::move(p);
    }

    DrumRunOutcome finish() {
        DrumRunOutcome o;
        if (!child_->exited_normally()) {
            // Ended by a signal: the one we sent is a cancel, any other is an
            // analyzer that died before it wrote a report.
            o.kind = cancelled_ ? DrumRunOutcome::Kind::Cancelled : DrumRunOutcome::Kind::Interrupted;
            return o;
        }
        const int code = child_->exit_code();
        if (code == 130) {
            o.kind = DrumRunOutcome::Kind::Cancelled;
            return o;
        }
        if (code == 0) return read_drum_outcome(report_);
        if (code == 1 || code == 2) {
            std::string m = first_line(read_file(err_));
            if (m.empty()) m = code == 2 ? "the analyzer was called wrongly" : "the pass failed";
            return failed(m);
        }
        o.kind = DrumRunOutcome::Kind::Interrupted;
        return o;
    }

    std::string exe_, dir_, report_, err_, out_;
    std::unique_ptr<platform::ChildProcess> child_;
    bool cancelled_ = false;
    DrumRunProgress progress_;
};

}  // namespace

std::unique_ptr<DrumRunner> make_drum_process_runner(const std::string& exe, std::string& why) {
    const std::string path = resolve_exe(exe);
    std::error_code ec;
    if (path.empty() || !fs::exists(path, ec)) {
        why = "the analyzer (sonora-analyze) was not found" + (path.empty() ? std::string() : ": " + path);
        return nullptr;
    }
    return std::make_unique<ProcessRunner>(path);
}

}  // namespace sonora::ui_tone_match
