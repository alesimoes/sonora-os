// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_drum_kit/kit_process_runner.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "sonora/platform/process.h"

namespace sonora::ui_drum_kit {
namespace fs = std::filesystem;

namespace {

const char* kind_word(drumkit::SourceKind k) {
    switch (k) {
    case drumkit::SourceKind::Drums: return "drums";
    case drumkit::SourceKind::Kick: return "kick";
    case drumkit::SourceKind::Snare: return "snare";
    case drumkit::SourceKind::Mix: break;
    }
    return "mix";
}

std::string read_all(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

std::string resolve_exe(const std::string& given) {
    if (!given.empty()) return given;
    if (const char* env = std::getenv("SONORA_ANALYZE_EXE"); env && *env) return env;
    const std::string dir = platform::executable_dir();
    if (dir.empty()) return {};
    fs::path exe = fs::path(dir) / "sonora-analyze";
    std::error_code ec;
    if (!fs::exists(exe, ec)) exe.replace_extension(".exe");
    return exe.string();
}

class ProcessRunner final : public KitRunner {
public:
    ProcessRunner(std::string exe, std::string work) : exe_(std::move(exe)), work_(std::move(work)) {}

    bool start(const std::vector<std::string>& args, std::string& error) override {
        child_.reset();
        cancelled_ = false;
        std::error_code ec;
        fs::create_directories(work_, ec);
        err_ = (fs::path(work_) / "analyser-errors.txt").string();
        fs::remove(err_, ec);
        std::vector<std::string> argv{exe_};
        argv.insert(argv.end(), args.begin(), args.end());
        platform::ChildProcess::Options opt;
        opt.stdout_path = (fs::path(work_) / "analyser-output.txt").string();
        opt.stderr_path = err_;
        opt.own_group = true;
        std::string why;
        child_ = platform::ChildProcess::spawn(argv, opt, why);
        if (!child_) error = "could not start the analyser: " + why;
        return child_ != nullptr;
    }

    bool poll(RunOutcome& out) override {
        if (!child_ || child_->running()) return false;
        out = {};
        const int code = child_->exited_normally() ? child_->exit_code() : -1;
        if (code == 0) {
            out.kind = RunOutcome::Kind::Done;
        } else if (code == 130 || cancelled_) {
            out.kind = RunOutcome::Kind::Cancelled;
        } else {
            out.message = failure_sentence(read_all(err_));
            if (out.message.empty())
                out.message = code < 0 ? "the analyser stopped unexpectedly" : "the analyser failed";
        }
        child_.reset();
        return true;
    }

    void cancel() override {
        cancelled_ = true;
        if (child_) child_->terminate();
    }

private:
    std::string exe_, work_, err_;
    std::unique_ptr<platform::ChildProcess> child_;
    bool cancelled_ = false;
};

}  // namespace

std::string failure_sentence(const std::string& errors) {
    std::istringstream in(errors);
    std::string line, last;
    while (std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
        if (!line.empty()) last = line;
    }
    const std::string command = "sonora-analyze: drum-kit ";
    if (last.compare(0, command.size(), command) != 0) return last;
    const std::size_t verb_end = last.find(": ", command.size());
    return verb_end == std::string::npos ? last : last.substr(verb_end + 2);
}

std::vector<std::string> analyze_args(const AnalyzeRequest& r) {
    std::vector<std::string> a{"drum-kit", "analyze", r.audio, "--kind", kind_word(r.kind)};
    if (r.to_s > r.from_s) {
        char region[64];
        std::snprintf(region, sizeof region, "%.3f:%.3f", r.from_s, r.to_s);
        a.insert(a.end(), {"--region", region});
    }
    // HPSS is never used for a sample's audio (it strips a kick's body).
    a.insert(a.end(), {"--separate", r.kind == drumkit::SourceKind::Mix ? "auto" : "none"});
    a.insert(a.end(), {"--work", r.work_dir, "--out", r.out});
    return a;
}

std::vector<std::string> audition_args(const std::string& hits, const std::string& id, const std::string& out) {
    return {"drum-kit", "audition", "--hits", hits, "--id", id, "--out", out};
}

std::vector<std::string> build_args(const std::string& hits, const std::string& name, const std::string& out) {
    return {"drum-kit", "build", "--hits", hits, "--name", name, "--out", out};
}

std::unique_ptr<KitRunner> make_kit_process_runner(const std::string& exe, const std::string& work_dir,
                                                   std::string& why) {
    const std::string path = resolve_exe(exe);
    std::error_code ec;
    if (path.empty() || !fs::exists(path, ec)) {
        why = "the analyser (sonora-analyze) was not found" + (path.empty() ? std::string() : ": " + path);
        return nullptr;
    }
    return std::make_unique<ProcessRunner>(path, work_dir);
}

}  // namespace sonora::ui_drum_kit
