// SPDX-License-Identifier: GPL-3.0-or-later
//
// Running `sonora-analyze tonematch-neural` as a separate process: the
// argument list, the progress lines read from stdout, and every way a fit
// ends (report, cancel with and without a report, the analyzer's own
// failure, a crash before a report). The analyzer is a small shell script
// that plays each ending from the contract's fake trainer lines and report,
// so no real fit runs here.
#include <sys/stat.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <thread>

#include "sonora/ui_tone_match/neural_fakes.h"
#include "sonora/ui_tone_match/runner_support.h"
#include "tone_match_test_support.h"

using namespace sonora::ui_tone_match;
namespace analyze = sonora::analyze;
namespace fs = std::filesystem;

namespace {

struct Dir {
    fs::path path;
    Dir() {
        std::error_code ec;
        path = fs::temp_directory_path(ec) / ("sonora-tmn-test-" + std::to_string(::getpid()));
        fs::create_directories(path, ec);
    }
    ~Dir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    std::string script(const char* name, const std::string& body) const {
        const fs::path p = path / name;
        std::ofstream(p) << "#!/bin/sh\nfor a in \"$@\"; do out=\"$a\"; done\n" << body << "\n";
        ::chmod(p.c_str(), 0755);
        return p.string();
    }
    std::string file(const char* name, const std::string& text) const {
        const fs::path p = path / name;
        std::ofstream(p) << text;
        return p.string();
    }
    std::string lines_file() const {
        std::string all;
        for (const std::string& l : analyze::fakes::fake_trainer_lines(3)) all += l + "\n";
        return file("lines.txt", all);
    }
    std::string report_file(bool cancelled = false) const {
        analyze::TonematchNeuralReport r = analyze::fakes::fake_neural_report();
        if (cancelled) r.stop = analyze::FitStop::Cancelled;
        return file("report.json", analyze::format_neural_report(r));
    }
};

NeuralRequest request() {
    NeuralRequest r;
    r.reference_path = "/refs/my reference.wav";
    r.di_path = "/takes/di.wav";
    r.region_start_s = 5.0;
    r.region_end_s = 25.5;
    r.session_dir = "/sessions/one";
    return r;
}

// Polls until the run ends; the bound is progress (a count of polls), never
// a clock, and the process ends by itself.
bool finish(NeuralRunner& r, NeuralProgress& p, NeuralOutcome& o) {
    for (int i = 0; i < 50'000'000; ++i) {
        if (r.poll(p, o)) return true;
        std::this_thread::yield();
    }
    return false;
}

int test_arguments() {
    const auto a = neural_args(request(), "/tmp/r.json");
    const std::vector<std::string> want = {"tonematch-neural", "/refs/my reference.wav", "--region", "5.000:25.500",
                                           "--di", "/takes/di.wav", "--mode", "isolated", "--budget", "fast",
                                           "--good-enough", "on", "--session", "/sessions/one", "--out", "/tmp/r.json"};
    CHECK(a == want);  // the reference path goes through untouched
    NeuralRequest c = request();
    c.mode = NeuralMode::Capture;
    c.di_path.clear();
    c.dry_path = "/takes/dry.wav";
    c.budget = Budget::Best;
    c.good_enough = false;
    const auto b = neural_args(c, "x");
    // The dry is both the pair's input and the warm start's source.
    const std::vector<std::string> want_c = {"tonematch-neural", "/refs/my reference.wav", "--region", "5.000:25.500",
                                             "--di", "/takes/dry.wav", "--dry", "/takes/dry.wav", "--mode",
                                             "capture", "--budget", "best", "--good-enough", "off", "--session",
                                             "/sessions/one", "--out", "x"};
    CHECK(b == want_c);
    NeuralRequest m = request();
    m.mode = NeuralMode::Mix;
    CHECK(neural_args(m, "x")[7] == "mix");
    return 0;
}

int test_progress_and_a_report_end_the_run() {
    Dir d;
    std::string why;
    auto runner = make_neural_process_runner(
        d.script("ok.sh", "cat '" + d.lines_file() + "'\ncp '" + d.report_file() + "' \"$out\""), why);
    CHECK(runner && runner->start(request(), why));
    NeuralProgress p;
    NeuralOutcome o;
    CHECK(finish(*runner, p, o));
    CHECK(o.kind == NeuralOutcome::Kind::Report && o.has_report);
    CHECK(o.report.kept == analyze::Kept::Neural && o.report.features.size() == 2);
    CHECK(p.known && p.last.phase == analyze::FitPhase::Verifying && p.last.step == 12 && p.last.total_steps == 12);
    return 0;
}

// A log line, a refused line and a half line are not progress.
int test_only_the_schemas_lines_are_progress() {
    Dir d;
    std::string why;
    const std::string good = analyze::fakes::fake_trainer_lines(1)[0];
    auto runner = make_neural_process_runner(
        d.script("noisy.sh", "echo 'warming up the GPU'\necho '{\"schema\":\"other/1\",\"step\":1}'\ncat '" +
                                 d.file("one.txt", good + "\n") + "'\nprintf '{\"half'\nexit 130"),
        why);
    CHECK(runner && runner->start(request(), why));
    NeuralProgress p;
    NeuralOutcome o;
    CHECK(finish(*runner, p, o));
    CHECK(p.known && p.last.phase == analyze::FitPhase::Baseline && p.last.step == 1);
    return 0;
}

int test_the_analyzers_own_failure_is_shown() {
    Dir d;
    std::string why;
    auto runner = make_neural_process_runner(
        d.script("fail.sh", "echo 'tonematch-neural: the dry and the reference do not align' >&2\nexit 1"), why);
    CHECK(runner && runner->start(request(), why));
    NeuralProgress p;
    NeuralOutcome o;
    CHECK(finish(*runner, p, o));
    CHECK(o.kind == NeuralOutcome::Kind::Failed && !o.has_report);
    CHECK_EQ_STR(o.message, "tonematch-neural: the dry and the reference do not align");
    return 0;
}

int test_exit_130_is_cancelled_with_or_without_a_report() {
    Dir d;
    std::string why;
    auto runner = make_neural_process_runner(d.script("c.sh", "exit 130"), why);
    CHECK(runner && runner->start(request(), why));
    NeuralProgress p;
    NeuralOutcome o;
    CHECK(finish(*runner, p, o) && o.kind == NeuralOutcome::Kind::Cancelled && !o.has_report);

    auto with = make_neural_process_runner(d.script("cr.sh", "cp '" + d.report_file(true) + "' \"$out\"\nexit 130"), why);
    CHECK(with && with->start(request(), why));
    NeuralOutcome o2;
    CHECK(finish(*with, p, o2) && o2.kind == NeuralOutcome::Kind::Cancelled && o2.has_report);
    CHECK(o2.report.stop == analyze::FitStop::Cancelled);
    return 0;
}

int test_cancel_ends_the_process() {
    Dir d;
    std::string why;
    auto runner = make_neural_process_runner(d.script("slow.sh", "exec sleep 600"), why);
    CHECK(runner && runner->start(request(), why));
    runner->cancel();
    NeuralProgress p;
    NeuralOutcome o;
    CHECK(finish(*runner, p, o));
    CHECK(o.kind == NeuralOutcome::Kind::Cancelled && !o.has_report);
    return 0;
}

int test_a_crash_or_no_report_is_interrupted() {
    Dir d;
    std::string why;
    auto crash = make_neural_process_runner(d.script("crash.sh", "kill -9 $$"), why);
    CHECK(crash && crash->start(request(), why));
    NeuralProgress p;
    NeuralOutcome o;
    CHECK(finish(*crash, p, o) && o.kind == NeuralOutcome::Kind::Interrupted);
    auto nothing = make_neural_process_runner(d.script("nothing.sh", "exit 0"), why);
    CHECK(nothing && nothing->start(request(), why));
    NeuralOutcome o2;
    CHECK(finish(*nothing, p, o2) && o2.kind == NeuralOutcome::Kind::Interrupted);
    return 0;
}

int test_an_unreadable_report_is_a_failure_not_a_guess() {
    Dir d;
    std::string why;
    auto runner = make_neural_process_runner(d.script("bad.sh", "echo '{\"schema\":99}' > \"$out\""), why);
    CHECK(runner && runner->start(request(), why));
    NeuralProgress p;
    NeuralOutcome o;
    CHECK(finish(*runner, p, o));
    CHECK(o.kind == NeuralOutcome::Kind::Failed && !o.has_report && !o.message.empty());
    return 0;
}

int test_a_missing_analyzer_refuses() {
    std::string why;
    CHECK(make_neural_process_runner("/no/such/sonora-analyze", why) == nullptr);
    CHECK(why.find("not found") != std::string::npos);
    return 0;
}

int test_the_tail_reader_reads_each_line_once() {
    Dir d;
    const std::string path = d.file("tail.txt", "one\ntwo\npart");
    TailReader t(path);
    std::vector<std::string> lines;
    t.read(lines);
    CHECK(lines == (std::vector<std::string>{"one", "two"}));  // the half line waits
    { std::ofstream(path, std::ios::app) << "ial\nthree\n"; }
    t.read(lines);
    CHECK(lines == (std::vector<std::string>{"one", "two", "partial", "three"}));
    t.read(lines);
    CHECK(lines.size() == 4);
    return 0;
}

int test_the_fake_runner_plays_the_contracts_lines() {
    FakeNeuralRunner fake;
    fake.steps = fake_neural_steps(3);
    fake.outcome = fake_report_outcome();
    std::string why;
    CHECK(fake.start(request(), why));
    NeuralProgress p;
    NeuralOutcome o;
    int polls = 0;
    while (!fake.poll(p, o)) ++polls;
    CHECK(polls == 12 && p.last.phase == analyze::FitPhase::Verifying);
    CHECK(o.kind == NeuralOutcome::Kind::Report && o.report.tier == sonora::tonematch::Tier::Matched);
    return 0;
}

}  // namespace

int main() {
    int rc = 0;
    rc |= test_arguments();
    rc |= test_progress_and_a_report_end_the_run();
    rc |= test_only_the_schemas_lines_are_progress();
    rc |= test_the_analyzers_own_failure_is_shown();
    rc |= test_exit_130_is_cancelled_with_or_without_a_report();
    rc |= test_cancel_ends_the_process();
    rc |= test_a_crash_or_no_report_is_interrupted();
    rc |= test_an_unreadable_report_is_a_failure_not_a_guess();
    rc |= test_a_missing_analyzer_refuses();
    rc |= test_the_tail_reader_reads_each_line_once();
    rc |= test_the_fake_runner_plays_the_contracts_lines();
    if (!rc) std::puts("ui_tone_match neural runner: ok");
    return rc;
}
