// SPDX-License-Identifier: GPL-3.0-or-later
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "sonora/json/json.h"
#include "sonora/platform/process.h"
#include "sonora/ui_vocal_glue/vocal_glue_job.h"

namespace sonora::ui_vocal_glue {

namespace fs = std::filesystem;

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

std::string unique_path(const char* tag, const char* ext) {
    static std::atomic<unsigned> counter{0};
    const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path(ec);
    return (dir / (std::string("sonora-vocalglue-") + tag + "-" + std::to_string(tick) + "-" +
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

// The last progress the analyzer's stderr holds, for this kind of job.
void last_progress(const std::string& text, JobRequest::Kind kind, JobProgress& p) {
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        double f = 0.0;
        int e = 0, b = 0;
        if (kind == JobRequest::Kind::Harmony && parse_harmony_progress(line, f)) {
            p.known = true;
            p.fraction = f;
        } else if (kind == JobRequest::Kind::Seat && parse_seat_progress(line, e, b)) {
            p.known = true;
            p.evaluation = e;
            p.budget = b;
        }
    }
}

class ProcessRunner final : public VocalGlueRunner {
public:
    explicit ProcessRunner(std::string exe)
        : exe_(std::move(exe)),
          spec_(unique_path("spec", ".json")),
          report_(unique_path("report", ".json")),
          err_(unique_path("err", ".txt")),
          out_(unique_path("out", ".txt")) {}

    ~ProcessRunner() override {
        child_.reset();  // ends a child still running before its files go
        std::error_code ec;
        for (const std::string* f : {&spec_, &report_, &err_, &out_}) fs::remove(*f, ec);
    }

    bool start(const JobRequest& r, std::string& error) override {
        if (child_) {
            error = "a job is already running";
            return false;
        }
        if (r.kind == JobRequest::Kind::Harmony && !write_spec(r, error)) return false;
        std::error_code ec;
        fs::remove(report_, ec);
        std::vector<std::string> argv{exe_};
        for (auto& a : job_args(r, spec_, report_)) argv.push_back(std::move(a));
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
        kind_ = r.kind;
        cancelled_ = false;
        progress_ = {};
        return true;
    }

    bool poll(JobProgress& progress, JobOutcome& out) override {
        if (!child_) {
            out.kind = JobOutcome::Kind::Failed;
            out.message = "no job is running";
            return true;
        }
        last_progress(read_file(err_), kind_, progress_);
        progress = progress_;
        if (child_->running()) return false;
        last_progress(read_file(err_), kind_, progress_);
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
    bool write_spec(const JobRequest& r, std::string& error) {
        std::string text, why;
        if (!json::write(analyze::harmony_spec_json(r.spec), text, why)) {
            error = "the harmony spec cannot be written: " + why;
            return false;
        }
        std::ofstream f(spec_, std::ios::binary | std::ios::trunc);
        f << text;
        if (!f.good()) {
            error = "the harmony spec cannot be written to " + spec_;
            return false;
        }
        return true;
    }

    JobOutcome finish() {
        JobOutcome o;
        if (!child_->exited_normally()) {
            // Ended by a signal: the one we sent is a cancel, any other is
            // an analyzer that died before it wrote a report.
            o.kind = cancelled_ ? JobOutcome::Kind::Cancelled : JobOutcome::Kind::Interrupted;
            return o;
        }
        const int code = child_->exit_code();
        if (code == 130) {
            o.kind = JobOutcome::Kind::Cancelled;
            return o;
        }
        if (code == 0) return report_outcome();
        if (code == 1 || code == 2) {
            o.kind = JobOutcome::Kind::Failed;
            o.message = first_line(read_file(err_));
            if (o.message.empty()) o.message = code == 2 ? "the analyzer was called wrongly" : "the pass failed";
            return o;
        }
        o.kind = JobOutcome::Kind::Interrupted;
        return o;
    }

    JobOutcome report_outcome() {
        JobOutcome o;
        const std::string text = read_file(report_);
        if (text.empty()) {
            o.kind = JobOutcome::Kind::Interrupted;
            return o;
        }
        std::string error;
        bool ok = false;
        switch (kind_) {
        case JobRequest::Kind::DetectKey: ok = parse_key_report(text, o.key, error); break;
        case JobRequest::Kind::Harmony: ok = analyze::parse_harmony_report(text, o.harmony, error); break;
        case JobRequest::Kind::Seat: ok = analyze::parse_seat_report(text, o.seat, error); break;
        }
        o.kind = ok ? JobOutcome::Kind::Done : JobOutcome::Kind::Failed;
        if (!ok) o.message = error;
        return o;
    }

    std::string exe_, spec_, report_, err_, out_;
    std::unique_ptr<platform::ChildProcess> child_;
    JobRequest::Kind kind_ = JobRequest::Kind::Harmony;
    bool cancelled_ = false;
    JobProgress progress_;
};

}  // namespace

std::unique_ptr<VocalGlueRunner> make_process_runner(const std::string& exe, std::string& why) {
    const std::string path = resolve_exe(exe);
    std::error_code ec;
    if (path.empty() || !fs::exists(path, ec)) {
        why = "the analyzer (sonora-analyze) was not found" + (path.empty() ? std::string() : ": " + path);
        return nullptr;
    }
    return std::make_unique<ProcessRunner>(path);
}

}  // namespace sonora::ui_vocal_glue
