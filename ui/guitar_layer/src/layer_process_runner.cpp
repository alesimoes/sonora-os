// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_guitar_layer/layer_process_runner.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "sonora/platform/process.h"

namespace sonora::ui_guitar_layer {

namespace fs = std::filesystem;

std::vector<std::string> analyze_args(const AnalyzeRequest& r, const std::string& bounce, const std::string& out) {
    char num[32];
    std::snprintf(num, sizeof num, "%.3f", r.threshold);
    std::vector<std::string> a{"guitar-layer", "analyze", bounce, "--source", r.strip_name};
    if (!r.strip_id.empty()) a.insert(a.end(), {"--strip", r.strip_id});
    a.insert(a.end(), {"--threshold", num, "--out", out});
    return a;
}

std::vector<std::string> render_args(const RenderRequest& r, const std::string& bounce, const std::string& doc_in,
                                     const std::string& session_dir, const std::string& out) {
    std::vector<std::string> a{"guitar-layer", "render", bounce, "--analysis", doc_in, "--session", session_dir};
    if (!r.reference_path.empty()) a.insert(a.end(), {"--reference", r.reference_path});
    a.insert(a.end(), {"--out", out});
    return a;
}

namespace {

constexpr int kStepBounce = 1;
constexpr int kStepRun = 2;

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

bool write_file(const std::string& path, const std::string& text) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f << text;
    return f.good();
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
    return (dir / (std::string("sonora-guitar-layer-") + tag + "-" + std::to_string(tick) + "-" +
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

// Two phases on one timer: the engine bounces the strip (skipped when the
// last bounce was of the same strip), then the analyser runs on that file.
class ProcessRunner final : public LayerRunner {
public:
    ProcessRunner(std::unique_ptr<BusRenderer> bounce, std::function<std::string()> folder, std::string exe)
        : bounce_(std::move(bounce)),
          folder_(std::move(folder)),
          exe_(std::move(exe)),
          doc_in_(unique_path("in", ".json")),
          doc_out_(unique_path("out", ".json")),
          err_(unique_path("err", ".txt")),
          out_(unique_path("stdout", ".txt")) {}

    ~ProcessRunner() override {
        child_.reset();   // ends a child still running before its files go
        clear_scratch();
        drop_bus_file();
    }

    bool start_analyze(const AnalyzeRequest& r, std::string& error) override {
        analyze_ = r;
        rendering_ = false;
        return begin(r.strip_id, true, error);
    }

    bool start_render(const RenderRequest& r, std::string& error) override {
        render_ = r;
        rendering_ = true;
        clear_scratch();
        if (!write_file(doc_in_, r.document_json)) {
            error = "the edited notes could not be written for the render";
            return false;
        }
        return begin(r.strip_id, bus_file_.empty() || bus_strip_ != r.strip_id, error);
    }

    bool poll(LayerProgress& progress, LayerOutcome& out) override {
        if (!child_) return poll_bounce(progress, out);
        progress.step = kStepRun;
        if (child_->running()) return false;
        out = finish();
        child_.reset();
        return true;
    }

    void cancel() override {
        cancelled_ = true;
        if (child_) child_->terminate();
        else if (bounce_) bounce_->cancel();
    }

private:
    bool begin(const std::string& strip, bool bounce, std::string& error) {
        cancelled_ = false;
        waiting_bounce_ = bounce;
        if (!bounce) return true;
        drop_bus_file();
        bus_strip_ = strip;
        if (!bounce_ || !bounce_->start(strip, error)) {
            if (error.empty()) error = "the guitar could not be rendered";
            return false;
        }
        return true;
    }

    bool poll_bounce(LayerProgress& progress, LayerOutcome& out) {
        if (waiting_bounce_) {
            progress.step = kStepBounce;
            std::string path, error;
            switch (bounce_->poll(path, error)) {
            case BusRenderer::Status::Running: return false;
            case BusRenderer::Status::Cancelled: out.kind = LayerOutcome::Kind::Cancelled; return true;
            case BusRenderer::Status::Failed:
                out.kind = LayerOutcome::Kind::Failed;
                out.message = error.empty() ? "the guitar could not be rendered" : error;
                return true;
            case BusRenderer::Status::Done: break;
            }
            bus_file_ = path;
            waiting_bounce_ = false;
        }
        if (cancelled_) {
            out.kind = LayerOutcome::Kind::Cancelled;
            return true;
        }
        if (!spawn(out.message)) {
            out.kind = LayerOutcome::Kind::Failed;
            return true;
        }
        progress.step = kStepRun;
        return false;
    }

    void clear_scratch() {
        std::error_code ec;
        for (const std::string& p : {doc_in_, doc_out_, err_, out_}) fs::remove(p, ec);
    }

    void drop_bus_file() {
        if (bus_file_.empty()) return;
        std::error_code ec;
        fs::remove(bus_file_, ec);
        bus_file_.clear();
    }

    bool spawn(std::string& error) {
        std::error_code ec;
        fs::remove(doc_out_, ec);
        fs::remove(err_, ec);
        std::vector<std::string> argv{exe_};
        const std::string folder = folder_ ? folder_() : std::string();
        const auto args = rendering_ ? render_args(render_, bus_file_, doc_in_, folder, doc_out_)
                                     : analyze_args(analyze_, bus_file_, doc_out_);
        argv.insert(argv.end(), args.begin(), args.end());
        platform::ChildProcess::Options opt;
        opt.stdout_path = out_;
        opt.stderr_path = err_;
        opt.own_group = true;
        std::string spawn_error;
        child_ = platform::ChildProcess::spawn(argv, opt, spawn_error);
        if (!child_) error = "could not start the analyser: " + spawn_error;
        return child_ != nullptr;
    }

    LayerOutcome finish() {
        LayerOutcome o;
        if (!child_->exited_normally()) {
            o.kind = cancelled_ ? LayerOutcome::Kind::Cancelled : LayerOutcome::Kind::Interrupted;
            return o;
        }
        const int code = child_->exit_code();
        if (code == 130) {
            o.kind = LayerOutcome::Kind::Cancelled;
        } else if (code == 0) {
            o.document_json = read_file(doc_out_);
            o.kind = o.document_json.empty() ? LayerOutcome::Kind::Interrupted : LayerOutcome::Kind::Document;
        } else if (code == 1 || code == 2) {
            o.kind = LayerOutcome::Kind::Failed;
            o.message = first_line(read_file(err_));
            if (o.message.empty()) o.message = code == 2 ? "the analyser was called wrongly" : "the analysis failed";
        } else {
            o.kind = LayerOutcome::Kind::Interrupted;
        }
        return o;
    }

    std::unique_ptr<BusRenderer> bounce_;
    std::function<std::string()> folder_;
    std::string exe_, doc_in_, doc_out_, err_, out_, bus_file_, bus_strip_;
    std::unique_ptr<platform::ChildProcess> child_;
    AnalyzeRequest analyze_;
    RenderRequest render_;
    bool rendering_ = false, waiting_bounce_ = false, cancelled_ = false;
};

}  // namespace

std::unique_ptr<LayerRunner> make_layer_process_runner(std::unique_ptr<BusRenderer> bounce,
                                                       std::function<std::string()> session_folder,
                                                       const std::string& exe, std::string& why) {
    const std::string path = resolve_exe(exe);
    std::error_code ec;
    if (path.empty() || !fs::exists(path, ec)) {
        why = "the analyser (sonora-analyze) was not found" + (path.empty() ? std::string() : ": " + path);
        return nullptr;
    }
    if (!bounce) {
        why = "this engine cannot render the guitar";
        return nullptr;
    }
    return std::make_unique<ProcessRunner>(std::move(bounce), std::move(session_folder), path);
}

}  // namespace sonora::ui_guitar_layer
