// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_guitar_rebuild/rebuild_process_runner.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "sonora/platform/process.h"

namespace sonora::ui_guitar_rebuild {

namespace fs = std::filesystem;

std::vector<std::string> rebuild_args(const RebuildRequest& r, const std::string& bus_file,
                                      const std::string& session_dir, const std::string& proposal_path) {
    char num[64];
    std::vector<std::string> a{"guitar-rebuild", r.reference_path};
    std::snprintf(num, sizeof num, "%.3f:%.3f", r.region_start_s, r.region_end_s);
    a.insert(a.end(), {"--region", num, "--bus", bus_file});
    if (!session_dir.empty()) a.insert(a.end(), {"--session", session_dir});
    std::snprintf(num, sizeof num, "%.2f", r.tolerance_db);
    a.insert(a.end(), {"--tolerance", num, "--phase", r.phase.empty() ? std::string("minimum") : r.phase});
    a.insert(a.end(), {"--out", proposal_path});
    return a;
}

namespace {

constexpr int kStepBounce = 1;
constexpr int kStepAnalyse = 2;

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
    return (dir / (std::string("sonora-guitar-rebuild-") + tag + "-" + std::to_string(tick) + "-" +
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

// Two phases on one timer: the engine renders the bus, then the analyser runs
// on that file. The bounce is scratch and goes with the runner; the matched
// render under the session folder stays, Apply names it.
class ProcessRunner final : public RebuildRunner {
public:
    ProcessRunner(std::unique_ptr<BusRenderer> bounce, std::function<std::string()> folder, std::string exe)
        : bounce_(std::move(bounce)),
          folder_(std::move(folder)),
          exe_(std::move(exe)),
          proposal_(unique_path("proposal", ".json")),
          err_(unique_path("err", ".txt")),
          out_(unique_path("out", ".txt")) {}

    ~ProcessRunner() override {
        child_.reset();   // ends a child still running before its files go
        clear_scratch();
        drop_bus_file();
    }

    bool start(const RebuildRequest& r, std::string& error) override {
        request_ = r;
        cancelled_ = false;
        if (!bounce_ || !bounce_->start(r.bus_id, error)) {
            if (error.empty()) error = "the guitar bus could not be rendered";
            return false;
        }
        return true;
    }

    bool poll(RunProgress& progress, RunOutcome& out) override {
        if (!child_) return poll_bounce(progress, out);
        progress.step = kStepAnalyse;
        if (child_->running()) return false;
        out = finish();
        child_.reset();
        drop_bus_file();   // the analyser has read it; the matched render is what stays
        return true;
    }

    void cancel() override {
        cancelled_ = true;
        if (child_) child_->terminate();
        else if (bounce_) bounce_->cancel();
    }

private:
    bool poll_bounce(RunProgress& progress, RunOutcome& out) {
        progress.step = kStepBounce;
        std::string path, error;
        switch (bounce_->poll(path, error)) {
        case BusRenderer::Status::Running: return false;
        case BusRenderer::Status::Cancelled: out.kind = RunOutcome::Kind::Cancelled; return true;
        case BusRenderer::Status::Failed:
            out.kind = RunOutcome::Kind::Failed;
            out.message = error.empty() ? "the guitar bus could not be rendered" : error;
            return true;
        case BusRenderer::Status::Done: break;
        }
        if (cancelled_) {
            out.kind = RunOutcome::Kind::Cancelled;
            return true;
        }
        if (!spawn(path, out.message)) {
            out.kind = RunOutcome::Kind::Failed;
            return true;
        }
        progress.step = kStepAnalyse;
        return false;
    }

    // A run must never read the proposal or the words of the one before it.
    void clear_scratch() {
        std::error_code ec;
        fs::remove(proposal_, ec);
        fs::remove(err_, ec);
        fs::remove(out_, ec);
    }

    void drop_bus_file() {
        if (bus_file_.empty()) return;
        std::error_code ec;
        fs::remove(bus_file_, ec);
        bus_file_.clear();
    }

    bool spawn(const std::string& bus_file, std::string& error) {
        clear_scratch();
        drop_bus_file();
        bus_file_ = bus_file;
        std::vector<std::string> argv{exe_};
        const std::string folder = folder_ ? folder_() : std::string();
        for (auto& a : rebuild_args(request_, bus_file, folder, proposal_)) argv.push_back(std::move(a));
        platform::ChildProcess::Options opt;
        opt.stdout_path = out_;
        opt.stderr_path = err_;
        opt.own_group = true;
        std::string spawn_error;
        child_ = platform::ChildProcess::spawn(argv, opt, spawn_error);
        if (!child_) error = "could not start the analyser: " + spawn_error;
        return child_ != nullptr;
    }

    RunOutcome finish() {
        RunOutcome o;
        if (!child_->exited_normally()) {
            o.kind = cancelled_ ? RunOutcome::Kind::Cancelled : RunOutcome::Kind::Interrupted;
            return o;
        }
        const int code = child_->exit_code();
        if (code == 130) {
            o.kind = RunOutcome::Kind::Cancelled;
        } else if (code == 0) {
            o.proposal_json = read_file(proposal_);
            o.kind = o.proposal_json.empty() ? RunOutcome::Kind::Interrupted : RunOutcome::Kind::Proposal;
        } else if (code == 1 || code == 2) {
            o.kind = RunOutcome::Kind::Failed;
            o.message = first_line(read_file(err_));
            if (o.message.empty()) o.message = code == 2 ? "the analyser was called wrongly" : "the analysis failed";
        } else {
            o.kind = RunOutcome::Kind::Interrupted;
        }
        return o;
    }

    std::unique_ptr<BusRenderer> bounce_;
    std::function<std::string()> folder_;
    std::string exe_, proposal_, err_, out_, bus_file_;
    std::unique_ptr<platform::ChildProcess> child_;
    RebuildRequest request_;
    bool cancelled_ = false;
};

}  // namespace

std::unique_ptr<RebuildRunner> make_process_runner(std::unique_ptr<BusRenderer> bounce,
                                                   std::function<std::string()> session_folder,
                                                   const std::string& exe, std::string& why) {
    const std::string path = resolve_exe(exe);
    std::error_code ec;
    if (path.empty() || !fs::exists(path, ec)) {
        why = "the analyser (sonora-analyze) was not found" + (path.empty() ? std::string() : ": " + path);
        return nullptr;
    }
    if (!bounce) {
        why = "this engine cannot render the guitar bus";
        return nullptr;
    }
    return std::make_unique<ProcessRunner>(std::move(bounce), std::move(session_folder), path);
}

}  // namespace sonora::ui_guitar_rebuild
