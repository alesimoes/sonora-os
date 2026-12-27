// SPDX-License-Identifier: GPL-3.0-or-later
#include "master_console_runner.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>
#include <utility>

#include "sonora/platform/process.h"

namespace sonora::ui {

namespace fs = std::filesystem;
namespace m2 = sonora::native::mastering2;

namespace {

std::string decimal(double v) {
    char text[64];
    std::snprintf(text, sizeof text, "%.6g", v);
    return text;
}

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

std::string first_line(const std::string& text) {
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line))
        if (line.find_first_not_of(" \t\r") != std::string::npos) return line;
    return {};
}

std::string unique_path(const char* tag, const char* ext) {
    static std::atomic<unsigned> counter{0};
    const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
    std::error_code ec;
    return (fs::temp_directory_path(ec) / (std::string("sonora-master2-") + tag + "-" + std::to_string(tick) + "-" +
                                           std::to_string(counter++) + ext))
        .string();
}

std::string resolve_exe(const std::string& given) {
    if (!given.empty()) return given;
    if (const char* env = std::getenv("SONORA_ANALYZE_EXE"); env != nullptr && *env != '\0') return env;
    const std::string dir = platform::executable_dir();
    return dir.empty() ? std::string() : (fs::path(dir) / "sonora-analyze").string();
}

class ProcessRunner final : public MasterConsoleRunner {
public:
    explicit ProcessRunner(std::string exe)
        : exe_(std::move(exe)), report_(unique_path("report", ".json")), err_(unique_path("err", ".txt")),
          out_(unique_path("out", ".txt")) {}

    ~ProcessRunner() override {
        child_.reset();  // ends a child still running before its files go
        std::error_code ec;
        for (const std::string& f : {report_, err_, out_}) fs::remove(f, ec);
    }

    bool start(const MasterConsoleRequest& r, std::string& error) override {
        std::vector<std::string> argv{exe_};
        for (std::string& a : master_console_args(r, report_)) argv.push_back(std::move(a));
        platform::ChildProcess::Options options;
        options.stdout_path = out_;
        options.stderr_path = err_;
        options.own_group = true;
        std::string why;
        child_ = platform::ChildProcess::spawn(argv, options, why);
        cancelled_ = false;
        if (child_) return true;
        error = "The analyser could not be started: " + why;
        return false;
    }

    bool poll(MasterConsoleOutcome& out) override {
        if (!child_) {
            out.message = "no analysis is running";
            return true;
        }
        if (child_->running()) return false;
        out = finish();
        child_.reset();
        return true;
    }

    void cancel() override {
        cancelled_ = true;
        if (child_) child_->terminate();
    }

private:
    MasterConsoleOutcome finish() const {
        MasterConsoleOutcome o;
        const bool normal = child_->exited_normally();
        const int code = normal ? child_->exit_code() : -1;
        if (cancelled_ || code == 130) {
            o.kind = MasterConsoleOutcome::Kind::Cancelled;
            return o;
        }
        if (code != 0) {
            o.message = first_line(read_file(err_));
            if (o.message.empty()) o.message = "The analyser stopped before it finished.";
            return o;
        }
        o.report_text = read_file(report_);
        if (analyze::master2::read_report(o.report_text, o.report, o.message))
            o.kind = MasterConsoleOutcome::Kind::Report;
        return o;
    }

    std::string exe_, report_, err_, out_;
    std::unique_ptr<platform::ChildProcess> child_;
    bool cancelled_ = false;
};

}  // namespace

std::vector<std::string> master_console_args(const MasterConsoleRequest& r, const std::string& report_path) {
    static const char* const kDestinations[] = {"streaming", "loud", "cd", "custom"};
    const analyze::master2::Request& s = r.settings;
    std::vector<std::string> a{"master2", r.mix_path, "--destination", kDestinations[s.destination]};
    // The two figures belong to Custom: naming them makes the run a custom one.
    if (s.destination == m2::kDestCustom) {
        a.insert(a.end(), {"--target-lufs", decimal(s.target_lufs), "--ceiling", decimal(s.ceiling_dbtp)});
    }
    std::string manual;
    for (std::size_t i = 0; i < s.manual.size(); ++i)
        if (s.manual[i]) manual += (manual.empty() ? "" : ",") + std::to_string(i + 1);
    if (!manual.empty()) a.insert(a.end(), {"--manual", manual});
    for (const analyze::master2::Setting& p : s.present) a.insert(a.end(), {"--set", p.id + "=" + decimal(p.value)});
    a.insert(a.end(), {"--out", report_path});
    return a;
}

std::unique_ptr<MasterConsoleRunner> make_master_console_runner(const std::string& exe, std::string& why) {
    const std::string path = resolve_exe(exe);
    std::error_code ec;
    if (path.empty() || !fs::exists(path, ec)) {
        why = "The analyser (sonora-analyze) is not installed" + (path.empty() ? std::string(".") : ": " + path);
        return nullptr;
    }
    return std::make_unique<ProcessRunner>(path);
}

}  // namespace sonora::ui
