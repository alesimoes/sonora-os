// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_master_assistant/master_runner.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "sonora/platform/process.h"

namespace sonora::ui_master {

namespace fs = std::filesystem;

std::vector<std::string> master_args(const MasterRequest& r, const std::string& report_path) {
    char num[64];
    std::vector<std::string> a{"master", r.mix_path, "--destination", analyze::master_destination_name(r.target.destination)};
    std::snprintf(num, sizeof num, "%.3f", r.target.lufs);
    a.push_back("--target-lufs");
    a.push_back(num);
    std::snprintf(num, sizeof num, "%.3f", r.target.ceiling_dbtp);
    a.push_back("--ceiling");
    a.push_back(num);
    if (!r.curve_path.empty()) {
        a.push_back("--curve");
        a.push_back(r.curve_path);
    }
    if (!r.low_end.empty()) {
        a.push_back("--low-end");
        a.push_back(r.low_end);
    }
    if (r.have_region) {
        std::snprintf(num, sizeof num, "%.3f:%.3f", r.region_start_s, r.region_end_s);
        a.push_back("--region");
        a.push_back(num);
    }
    if (r.quick) a.push_back("--quick");
    a.push_back("--out");
    a.push_back(report_path);
    return a;
}

bool parse_progress_line(const std::string& line, int& evaluation, int& budget) {
    const std::string key = "evaluation ";
    const std::size_t at = line.find(key);
    if (at == std::string::npos) return false;
    int e = 0, b = 0;
    if (std::sscanf(line.c_str() + at + key.size(), "%d of %d", &e, &b) != 2) return false;
    if (e < 0 || b <= 0 || e > b) return false;
    evaluation = e;
    budget = b;
    return true;
}

namespace {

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

bool last_progress(const std::string& text, int& evaluation, int& budget) {
    std::istringstream in(text);
    std::string line;
    bool any = false;
    while (std::getline(in, line)) {
        int e = 0, b = 0;
        if (parse_progress_line(line, e, b)) {
            evaluation = e;
            budget = b;
            any = true;
        }
    }
    return any;
}

std::string unique_path(const char* tag, const char* ext) {
    static std::atomic<unsigned> counter{0};
    const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path(ec);
    return (dir / (std::string("sonora-master-") + tag + "-" + std::to_string(tick) + "-" +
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

class ProcessRunner final : public MasterRunner {
public:
    explicit ProcessRunner(std::string exe)
        : exe_(std::move(exe)),
          report_(unique_path("report", ".json")),
          err_(unique_path("err", ".txt")),
          out_(unique_path("out", ".txt")) {}

    ~ProcessRunner() override {
        child_.reset();  // ends a child still running before its files go
        std::error_code ec;
        fs::remove(report_, ec);
        fs::remove(err_, ec);
        fs::remove(out_, ec);
    }

    bool start(const MasterRequest& r, std::string& error) override {
        std::vector<std::string> argv{exe_};
        for (auto& a : master_args(r, report_)) argv.push_back(std::move(a));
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

    bool poll(RunProgress& progress, RunOutcome& out) override {
        if (!child_) {
            out.kind = RunOutcome::Kind::Failed;
            out.message = "no analysis is running";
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
        int e = 0, b = 0;
        if (!last_progress(read_file(err_), e, b)) return;
        progress_.known = true;
        progress_.evaluation = e;
        progress_.budget = b;
    }

    RunOutcome finish() {
        RunOutcome o;
        if (!child_->exited_normally()) {
            // Ended by a signal: the one we sent is a cancel, any other is an
            // analyzer that died before it wrote a report.
            o.kind = cancelled_ ? RunOutcome::Kind::Cancelled : RunOutcome::Kind::Interrupted;
            return o;
        }
        const int code = child_->exit_code();
        if (code == 130) {
            o.kind = RunOutcome::Kind::Cancelled;
            return o;
        }
        if (code == 0) return report_outcome();
        if (code == 1 || code == 2) {
            o.kind = RunOutcome::Kind::Failed;
            o.message = first_line(read_file(err_));
            if (o.message.empty()) o.message = code == 2 ? "the analyzer was called wrongly" : "the pass failed";
            return o;
        }
        o.kind = RunOutcome::Kind::Interrupted;
        return o;
    }

    RunOutcome report_outcome() {
        RunOutcome o;
        const std::string text = read_file(report_);
        if (text.empty()) {
            o.kind = RunOutcome::Kind::Interrupted;
            return o;
        }
        std::string error;
        if (!analyze::parse_master_report(text, o.report, error)) {
            o.kind = RunOutcome::Kind::Failed;
            o.message = error;
            return o;
        }
        o.kind = RunOutcome::Kind::Report;
        return o;
    }

    std::string exe_, report_, err_, out_;
    std::unique_ptr<platform::ChildProcess> child_;
    bool cancelled_ = false;
    RunProgress progress_;
};

}  // namespace

std::unique_ptr<MasterRunner> make_process_runner(const std::string& exe, std::string& why) {
    const std::string path = resolve_exe(exe);
    std::error_code ec;
    if (path.empty() || !fs::exists(path, ec)) {
        why = "the analyzer (sonora-analyze) was not found" + (path.empty() ? std::string() : ": " + path);
        return nullptr;
    }
    return std::make_unique<ProcessRunner>(path);
}

}  // namespace sonora::ui_master
