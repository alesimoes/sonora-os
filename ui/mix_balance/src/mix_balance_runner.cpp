// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_mix_balance/mix_balance_runner.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "sonora/platform/process.h"

namespace sonora::ui_mix_balance {

namespace fs = std::filesystem;

namespace {

std::string quote(const std::string& s) {
    std::string o = "\"";
    for (unsigned char c : s) {
        switch (c) {
        case '"': o += "\\\""; break;
        case '\\': o += "\\\\"; break;
        case '\n': o += "\\n"; break;
        case '\r': o += "\\r"; break;
        case '\t': o += "\\t"; break;
        default:
            if (c < 0x20) {
                char b[8];
                std::snprintf(b, sizeof b, "\\u%04x", c);
                o += b;
            } else {
                o += static_cast<char>(c);
            }
        }
    }
    return o + "\"";
}

// A gain in dB as a JSON number with three decimals, built from integers so
// the process locale (a decimal comma under pt_BR) never reaches the file.
// The floor is the analyser's "off"; anything below it is the same silence.
std::string gain_text(double db) {
    constexpr double kFloorDb = -144.0, kTopDb = 48.0;
    const double g = std::isfinite(db) ? std::min(std::max(db, kFloorDb), kTopDb) : kFloorDb;
    const long long milli = std::llround(g * 1000.0);
    const unsigned long long a = static_cast<unsigned long long>(milli < 0 ? -milli : milli);
    std::string frac = std::to_string(a % 1000);
    frac.insert(0, 3 - frac.size(), '0');
    return (milli < 0 ? "-" : "") + std::to_string(a / 1000) + "." + frac;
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
    while (std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (!line.empty()) return line;
    }
    return {};
}

bool last_progress(const std::string& text, int& step) {
    std::istringstream in(text);
    std::string line;
    bool any = false;
    while (std::getline(in, line)) {
        int s = 0;
        if (parse_progress_line(line, s)) {
            step = s;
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
    return (dir / (std::string("sonora-mixbalance-") + tag + "-" + std::to_string(tick) + "-" +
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

class ProcessRunner final : public MixRunner {
public:
    explicit ProcessRunner(std::string exe)
        : exe_(std::move(exe)),
          manifest_(unique_path("manifest", ".json")),
          report_(unique_path("report", ".json")),
          err_(unique_path("err", ".txt")),
          out_(unique_path("out", ".txt")) {}

    ~ProcessRunner() override {
        child_.reset();  // ends a child still running before its files go
        std::error_code ec;
        for (const auto* p : {&manifest_, &report_, &err_, &out_}) fs::remove(*p, ec);
    }

    bool start(const MixRequest& r, std::string& error) override {
        {
            std::ofstream f(manifest_, std::ios::binary);
            f << manifest_json(r);
            if (!f) {
                error = "could not write the track manifest";
                return false;
            }
        }
        std::vector<std::string> argv{exe_};
        for (auto& a : mixbalance_args(r, manifest_, report_)) argv.push_back(std::move(a));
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
            out.message = "no search is running";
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
        int s = 0;
        if (!last_progress(read_file(err_), s)) return;
        progress_.known = true;
        progress_.step = s;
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
        if (!analyze::parse_mix_balance_report(text, analyze::MixLimits{}, o.report, error)) {
            o.kind = RunOutcome::Kind::Failed;
            o.message = error;
            return o;
        }
        o.kind = RunOutcome::Kind::Report;
        return o;
    }

    std::string exe_, manifest_, report_, err_, out_;
    std::unique_ptr<platform::ChildProcess> child_;
    bool cancelled_ = false;
    RunProgress progress_;
};

}  // namespace

std::string manifest_json(const MixRequest& r) {
    std::string o = "{\"tracks\": [";
    for (std::size_t i = 0; i < r.tracks.size(); ++i) {
        const ManifestEntry& t = r.tracks[i];
        if (i) o += ", ";
        o += "{\"id\": " + quote(t.id) + ", \"file\": " + quote(t.file) + ", \"name\": " + quote(t.name) +
             ", \"role\": " + quote(t.role) + ", \"gain_db\": " + gain_text(t.gain_db) +
             ", \"leader\": " + (t.leader ? "true" : "false") +
             (t.bus.empty() ? std::string() : ", \"bus\": " + quote(t.bus)) + "}";
    }
    return o + "]}\n";
}

std::vector<std::string> mixbalance_args(const MixRequest& r, const std::string& manifest_path,
                                         const std::string& report_path) {
    std::vector<std::string> a{"mixbalance", "--tracks", manifest_path};
    if (!r.reference_path.empty()) {
        a.push_back("--reference");
        a.push_back(r.reference_path);
    } else {
        a.push_back("--target");
        a.push_back(r.target);
    }
    if (r.have_region) {
        char region[64];
        std::snprintf(region, sizeof region, "%.3f:%.3f", r.region_start_s, r.region_end_s);
        a.push_back("--region");
        a.push_back(region);
    }
    a.push_back("--out");
    a.push_back(report_path);
    return a;
}

bool parse_progress_line(const std::string& line, int& step) {
    const std::string key = "mixbalance: step ";
    if (line.compare(0, key.size(), key) != 0) return false;
    int s = 0;
    if (std::sscanf(line.c_str() + key.size(), "%d", &s) != 1 || s < 0) return false;
    step = s;
    return true;
}

std::unique_ptr<MixRunner> make_process_runner(const std::string& exe, std::string& why) {
    const std::string path = resolve_exe(exe);
    std::error_code ec;
    if (path.empty() || !fs::exists(path, ec)) {
        why = "the analyzer (sonora-analyze) was not found" + (path.empty() ? std::string() : ": " + path);
        return nullptr;
    }
    return std::make_unique<ProcessRunner>(path);
}

}  // namespace sonora::ui_mix_balance
