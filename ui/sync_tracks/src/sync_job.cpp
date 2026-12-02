// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_sync_tracks/sync_job.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "sonora/platform/process.h"

namespace sonora::ui_sync_tracks {

namespace fs = std::filesystem;

namespace {

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

// The line that explains a failure: the last "sonora-analyze: ..." (the
// analyzer's own error), else the last line that is not progress. The first
// non-progress line was a progress line of a phase the parser did not know.
std::string failure_message(const std::string& text) {
    static const std::string kTag = "sonora-analyze: ";
    std::istringstream in(text);
    std::string line, tagged, other;
    int a = 0, b = 0;
    while (std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty() || parse_sync_progress(line, a, b)) continue;
        if (line.compare(0, kTag.size(), kTag) == 0) tagged = line.substr(kTag.size());
        else other = line;
    }
    return tagged.empty() ? other : tagged;
}

std::string unique_path(const char* tag, const char* ext) {
    static std::atomic<unsigned> counter{0};
    const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
    std::error_code ec;
    return (fs::temp_directory_path(ec) / (std::string("sonora-sync-") + tag + "-" + std::to_string(tick) + "-" +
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

class ProcessRunner final : public SyncJobRunner {
public:
    explicit ProcessRunner(std::string exe)
        : exe_(std::move(exe)), report_(unique_path("report", ".json")), err_(unique_path("err", ".txt")),
          out_(unique_path("out", ".txt")) {}

    ~ProcessRunner() override {
        child_.reset();
        std::error_code ec;
        for (const std::string* f : {&report_, &err_, &out_}) fs::remove(*f, ec);
    }

    bool start(const SyncJobRequest& r, std::string& error) override {
        if (child_) return error = "an analysis is already running", false;
        std::error_code ec;
        fs::remove(report_, ec);
        std::vector<std::string> argv{exe_};
        for (auto& a : sync_job_args(r, report_)) argv.push_back(std::move(a));
        platform::ChildProcess::Options opt;
        opt.stdout_path = out_;
        opt.stderr_path = err_;
        opt.own_group = true;
        std::string why;
        child_ = platform::ChildProcess::spawn(argv, opt, why);
        if (!child_) return error = "could not start the analyzer: " + why, false;
        cancelled_ = false;
        progress_ = {};
        return true;
    }

    bool poll(SyncJobProgress& progress, SyncJobOutcome& out) override {
        if (!child_) {
            out.kind = SyncJobOutcome::Kind::Failed;
            out.message = "no analysis is running";
            return true;
        }
        const bool running = child_->running();
        scan_progress(read_file(err_));
        progress = progress_;
        if (running) return false;
        out = finish();
        child_.reset();
        return true;
    }

    void cancel() override {
        cancelled_ = true;
        if (child_) child_->terminate();
    }

private:
    void scan_progress(const std::string& text) {
        std::istringstream in(text);
        std::string line;
        while (std::getline(in, line)) {
            int a = 0, b = 0;
            if (parse_sync_progress(line, a, b)) progress_ = {true, a, b, line.compare(0, 19, "sync-tracks: drums ") == 0};
        }
    }

    SyncJobOutcome finish() {
        SyncJobOutcome o;
        if (!child_->exited_normally()) {
            o.kind = cancelled_ ? SyncJobOutcome::Kind::Cancelled : SyncJobOutcome::Kind::Interrupted;
            return o;
        }
        const int code = child_->exit_code();
        if (code == 130) return o.kind = SyncJobOutcome::Kind::Cancelled, o;
        if (code == 1 || code == 2) {
            o.kind = SyncJobOutcome::Kind::Failed;
            o.message = failure_message(read_file(err_));
            if (o.message.empty()) o.message = "the analysis failed";
            return o;
        }
        if (code != 0) return o.kind = SyncJobOutcome::Kind::Interrupted, o;
        const std::string text = read_file(report_);
        if (text.empty()) return o.kind = SyncJobOutcome::Kind::Interrupted, o;
        std::string error;
        if (!analyze::parse_sync_report(text, o.report, error)) {
            o.kind = SyncJobOutcome::Kind::Failed;
            o.message = error;
            return o;
        }
        o.kind = SyncJobOutcome::Kind::Done;
        return o;
    }

    std::string exe_, report_, err_, out_;
    std::unique_ptr<platform::ChildProcess> child_;
    bool cancelled_ = false;
    SyncJobProgress progress_;
};

}  // namespace

std::vector<std::string> sync_job_args(const SyncJobRequest& r, const std::string& report_path) {
    std::vector<std::string> a{"sync-tracks", "--session", r.session_path, "--reference", r.reference};
    if (!r.tracks.empty()) {
        std::string ids;
        for (auto id : r.tracks) ids += (ids.empty() ? "" : ",") + std::to_string(id);
        a.push_back("--tracks");
        a.push_back(ids);
    }
    a.push_back("--tolerance");
    a.push_back(sync_decimal(r.tolerance_ms, 1));
    a.push_back("--strength");
    a.push_back(sync_decimal(r.strength, 2));
    a.push_back("--scan");
    a.push_back(sync_decimal(r.scan_ms, 0));
    a.push_back("--max-lag");
    a.push_back(sync_decimal(r.max_lag_ms, 0));
    if (!r.keep_feel.empty()) {
        std::string ids;
        for (auto id : r.keep_feel) ids += (ids.empty() ? "" : ",") + std::to_string(id);
        a.push_back("--keep-feel");
        a.push_back(ids);
    }
    // Phase 2 flags only when it is on, so a v1 run's command line is unchanged.
    if (r.align_drums) {
        a.push_back("--align-drums");
        a.push_back("--kit-preset");
        a.push_back(r.kit_preset);
        if (!r.kit.empty()) {
            std::string ids;
            for (auto id : r.kit) ids += (ids.empty() ? "" : ",") + std::to_string(id);
            a.push_back("--kit");
            a.push_back(ids);
        }
        if (r.write_tempo_map) a.push_back("--write-tempo-map");
    }
    a.push_back("--out");
    a.push_back(report_path);
    return a;
}

std::string sync_decimal(double v, int decimals) {
    long long scale = 1;
    for (int i = 0; i < decimals; ++i) scale *= 10;
    const bool neg = v < 0;
    const long long n = static_cast<long long>((neg ? -v : v) * static_cast<double>(scale) + 0.5);
    std::string frac = std::to_string(n % scale);
    while (static_cast<int>(frac.size()) < decimals) frac.insert(0, "0");
    return (neg ? "-" : "") + std::to_string(n / scale) + (decimals > 0 ? "." + frac : "");
}

bool parse_sync_progress(const std::string& line, int& step, int& steps) {
    int a = 0, b = 0;
    // "drums N of M" is the drum scan's own progress (cmd_synctracks p2_progress).
    const bool step_line = std::sscanf(line.c_str(), "sync-tracks: step %d of %d", &a, &b) == 2;
    if (!step_line && std::sscanf(line.c_str(), "sync-tracks: drums %d of %d", &a, &b) != 2) return false;
    if (a < 0 || b <= 0 || a > b) return false;
    step = a;
    steps = b;
    return true;
}

std::unique_ptr<SyncJobRunner> make_sync_process_runner(const std::string& exe, std::string& why) {
    const std::string path = resolve_exe(exe);
    std::error_code ec;
    if (path.empty() || !fs::exists(path, ec)) {
        why = "the analyzer (sonora-analyze) was not found" + (path.empty() ? std::string() : ": " + path);
        return nullptr;
    }
    return std::make_unique<ProcessRunner>(path);
}

}  // namespace sonora::ui_sync_tracks
