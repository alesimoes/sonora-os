// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_tone_match/drum_runner.h"

#include <cstdio>
#include <filesystem>
#include <sstream>

#include "sonora/json/json.h"
#include "sonora/platform/process.h"
#include "sonora/ui_tone_match/runner_support.h"

namespace sonora::ui_tone_match {

namespace fs = std::filesystem;

const std::vector<std::string>& drum_chain_plugins() {
    static const std::vector<std::string> ids = {"gate", "eq", "transient", "compressor", "saturator"};
    return ids;
}

std::vector<std::string> drum_args(const DrumRequest& r, const std::string& session_dir,
                                   const std::string& report_path) {
    char region[64];
    std::snprintf(region, sizeof region, "%.3f:%.3f", r.region_start_s, r.region_end_s);
    const char* mode = r.force_mix ? "mix" : (r.force_isolated ? "isolated" : "auto");
    return {"tonematch-drum",
            r.reference_path,
            "--class",
            analyze::instrument_class_name(r.cls),
            "--region",
            region,
            "--track",
            r.track_path,
            "--mode",
            mode,
            "--isolate",
            analyze::isolate_mode_name(r.isolate),
            "--budget",
            r.budget == analyze::FitBudget::Best ? "best" : "fast",
            "--good-enough",
            r.good_enough ? "on" : "off",
            "--session",
            session_dir,
            "--out",
            report_path};
}

bool parse_drum_progress_line(const std::string& line, DrumProgress& out) {
    analyze::TrainerProgress p;
    if (!analyze::parse_progress_line(line, p).empty()) return false;
    if (p.phase != analyze::FitPhase::Baseline || p.total_steps <= 0) return false;
    out.known = true;
    out.evaluation = static_cast<int>(p.step);
    out.budget = static_cast<int>(p.total_steps);
    out.best.clear();
    for (const auto& s : p.scores) {
        const std::size_t dot = s.first.find('.');
        if (dot == std::string::npos) continue;
        analyze::FeatureResidual r;
        r.family = s.first.substr(0, dot);
        r.value = s.first.substr(dot + 1);
        r.distance = s.second;
        r.tolerance = 1.0;
        r.verdict = analyze::verdict_for(r.distance, r.tolerance);
        out.best.push_back(std::move(r));
    }
    return true;
}

namespace {

template <class Parse>
bool read_json(const fs::path& file, const char* what, Parse parse, std::string& error) {
    const std::string text = read_whole_file(file.string());
    if (text.empty()) {
        error = std::string("the analyzer did not write the ") + what;
        return false;
    }
    json::Value root;
    json::Error pe;
    if (!json::parse(text, root, pe)) {
        error = std::string("the ") + what + " could not be read: " + pe.message;
        return false;
    }
    return parse(root, text, error);
}

bool read_hits(const fs::path& file, const char* what, analyze::HitMap& out, std::string& error) {
    const std::string text = read_whole_file(file.string());
    if (text.empty()) {
        error = std::string("the analyzer did not write the ") + what;
        return false;
    }
    const auto refusals = analyze::parse_hit_map(text, out);
    if (!refusals.empty()) {
        error = std::string("the ") + what + " could not be read: " + refusals.front();
        return false;
    }
    return true;
}

}  // namespace

bool load_drum_result(const std::string& report_path, const std::string& session_dir, DrumResult& out,
                      std::string& error) {
    DrumResult r;
    const std::string text = read_whole_file(report_path);
    if (text.empty()) {
        error = "the analyzer did not write a report";
        return false;
    }
    const auto refusals = analyze::parse_drum_report(text, r.report);
    if (!refusals.empty()) {
        error = "the analyzer's report could not be read: " + refusals.front();
        return false;
    }
    const fs::path dir = fs::path(session_dir) / "tonematch";
    const bool ok =
        read_json(dir / "drum_chain.json", "chain",
                  [&](const json::Value& root, const std::string&, std::string& e) {
                      return analyze::parse_chain_proposal(root, drum_chain_plugins(), r.chain, e);
                  },
                  error) &&
        read_hits(dir / "owner_hits.json", "hit map of your track", r.owner_hits, error) &&
        read_hits(dir / "reference_hits.json", "hit map of the reference", r.reference_hits, error);
    if (!ok) return false;
    out = std::move(r);
    return true;
}

namespace {

// The analyzer's failure sentence: its `sonora-analyze: ...` line, else the
// last line that is not a progress line (stderr carries both).
std::string failure_message(const std::string& err_text) {
    std::istringstream in(err_text);
    std::string line, tagged, other;
    const std::string tag = "sonora-analyze: ";
    while (std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty()) continue;
        DrumProgress ignored;
        if (parse_drum_progress_line(line, ignored)) continue;
        if (line.compare(0, tag.size(), tag) == 0) tagged = line.substr(tag.size());
        else other = line;
    }
    return !tagged.empty() ? tagged : other;
}

class ProcessDrumRunner final : public DrumRunner {
public:
    explicit ProcessDrumRunner(std::string exe)
        : exe_(std::move(exe)),
          session_(scratch_path("drum-session", "")),
          report_(scratch_path("drum-report", ".json")),
          err_(scratch_path("drum-err", ".txt")),
          out_(scratch_path("drum-out", ".txt")),
          tail_(err_) {}

    ~ProcessDrumRunner() override {
        child_.reset();  // ends a child still running before its files go
        std::error_code ec;
        fs::remove_all(session_, ec);
        fs::remove(report_, ec);
        fs::remove(err_, ec);
        fs::remove(out_, ec);
    }

    bool start(const DrumRequest& r, std::string& error) override {
        std::error_code ec;
        fs::create_directories(session_, ec);
        std::vector<std::string> argv{exe_};
        for (auto& a : drum_args(r, session_, report_)) argv.push_back(std::move(a));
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

    bool poll(DrumProgress& progress, DrumOutcome& out) override {
        if (!child_) {
            out.kind = DrumOutcome::Kind::Failed;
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
        std::vector<std::string> lines;
        tail_.read(lines);
        for (const std::string& l : lines) parse_drum_progress_line(l, progress_);
    }

    DrumOutcome finish() {
        DrumOutcome o;
        if (!child_->exited_normally()) {
            o.kind = cancelled_ ? DrumOutcome::Kind::Cancelled : DrumOutcome::Kind::Interrupted;
            return o;
        }
        const int code = child_->exit_code();
        if (code == 130) {
            o.kind = DrumOutcome::Kind::Cancelled;
            return o;
        }
        if (code == 0) {
            std::string error;
            if (read_whole_file(report_).empty()) {
                o.kind = DrumOutcome::Kind::Interrupted;
            } else if (load_drum_result(report_, session_, o.result, error)) {
                o.kind = DrumOutcome::Kind::Report;
            } else {
                o.kind = DrumOutcome::Kind::Failed;
                o.message = error;
            }
            return o;
        }
        if (code == 1 || code == 2) {
            o.kind = DrumOutcome::Kind::Failed;
            o.message = failure_message(read_whole_file(err_));
            if (o.message.empty()) o.message = code == 2 ? "the analyzer was called wrongly" : "the pass failed";
            return o;
        }
        o.kind = DrumOutcome::Kind::Interrupted;
        return o;
    }

    std::string exe_, session_, report_, err_, out_;
    TailReader tail_;
    std::unique_ptr<platform::ChildProcess> child_;
    bool cancelled_ = false;
    DrumProgress progress_;
};

}  // namespace

std::unique_ptr<DrumRunner> make_drum_process_runner(const std::string& exe, std::string& why) {
    const std::string path = resolve_analyzer(exe);
    std::error_code ec;
    if (path.empty() || !fs::exists(path, ec)) {
        why = "the analyzer (sonora-analyze) was not found" + (path.empty() ? std::string() : ": " + path);
        return nullptr;
    }
    return std::make_unique<ProcessDrumRunner>(path);
}

}  // namespace sonora::ui_tone_match
