// SPDX-License-Identifier: GPL-3.0-or-later
//
// Running the analyzer as a separate process: the argument list, the
// progress lines, and every way a run ends (report, cancel, the analyzer's
// own failure, a crash before a report). The analyzer is a small shell
// script that plays each ending, so no real analysis runs here.
#include <sys/stat.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <thread>

#include "tone_match_test_support.h"

using namespace sonora::ui_tone_match;
using namespace sonora::ui_tone_match::test;
namespace analyze = sonora::analyze;
namespace fs = std::filesystem;

namespace {

struct Dir {
    fs::path path;
    Dir() {
        std::error_code ec;
        path = fs::temp_directory_path(ec) / ("sonora-tm-test-" + std::to_string(::getpid()));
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
};

ToneMatchRequest request() {
    ToneMatchRequest r;
    r.reference_path = "/refs/my reference.wav";
    r.di_path = "/takes/di.wav";
    r.region_start_s = 5.0;
    r.region_end_s = 25.5;
    return r;
}

// Polls until the run ends; the bound is progress (a count of polls), never
// a clock, and the process ends by itself.
bool finish(ToneMatchRunner& r, RunProgress& p, RunOutcome& o) {
    for (int i = 0; i < 50'000'000; ++i) {
        if (r.poll(p, o)) return true;
        std::this_thread::yield();
    }
    return false;
}

int test_arguments() {
    const auto a = tonematch_args(request(), "/tmp/r.json");
    const std::vector<std::string> want = {"tonematch", "/refs/my reference.wav", "--region", "5.000:25.500",
                                           "--di", "/takes/di.wav", "--class", "guitar", "--isolate", "hpss",
                                           "--out", "/tmp/r.json"};
    CHECK(a == want);  // the reference path goes through untouched
    ToneMatchRequest r = request();
    r.isolate = analyze::IsolateMode::None;
    CHECK(tonematch_args(r, "x")[9] == "none");
    return 0;
}

int test_progress_lines() {
    int e = 0, b = 0;
    CHECK(parse_progress_line("tonematch: evaluation 132 of 400", e, b) && e == 132 && b == 400);
    CHECK(!parse_progress_line("evaluation 500 of 400", e, b));  // past its own budget
    CHECK(!parse_progress_line("evaluation x of 400", e, b));
    CHECK(!parse_progress_line("loading the reference", e, b));
    return 0;
}

int test_a_report_ends_the_run() {
    Dir d;
    analyze::TonematchReport rep = make_report(guitar_residuals(0.5), true);
    std::string json, err;
    CHECK(analyze::tonematch_report_to_json(rep, json, err));
    const std::string fixture = d.file("report.json", json);
    const std::string exe = d.script("ok.sh", "echo 'tonematch: evaluation 3 of 10' >&2\ncp '" + fixture + "' \"$out\"");
    std::string why;
    auto runner = make_process_runner(exe, why);
    CHECK(runner != nullptr);
    CHECK(runner->start(request(), why));
    RunProgress p;
    RunOutcome o;
    CHECK(finish(*runner, p, o));
    CHECK(o.kind == RunOutcome::Kind::Report);
    CHECK(o.report.proposal.steps.size() == 5);
    CHECK(p.known && p.evaluation == 3 && p.budget == 10);
    return 0;
}

int test_the_analyzers_own_failure_is_shown() {
    Dir d;
    std::string why;
    auto runner = make_process_runner(d.script("fail.sh", "echo 'tonematch: ml stem model not installed' >&2\nexit 1"), why);
    CHECK(runner && runner->start(request(), why));
    RunProgress p;
    RunOutcome o;
    CHECK(finish(*runner, p, o));
    CHECK(o.kind == RunOutcome::Kind::Failed);
    CHECK_EQ_STR(o.message, "tonematch: ml stem model not installed");
    return 0;
}

int test_exit_130_is_cancelled() {
    Dir d;
    std::string why;
    auto runner = make_process_runner(d.script("c.sh", "exit 130"), why);
    CHECK(runner && runner->start(request(), why));
    RunProgress p;
    RunOutcome o;
    CHECK(finish(*runner, p, o) && o.kind == RunOutcome::Kind::Cancelled);
    return 0;
}

int test_stop_ends_the_process_and_keeps_nothing() {
    Dir d;
    std::string why;
    auto runner = make_process_runner(d.script("slow.sh", "exec sleep 600"), why);
    CHECK(runner && runner->start(request(), why));
    runner->cancel();
    RunProgress p;
    RunOutcome o;
    CHECK(finish(*runner, p, o));
    CHECK(o.kind == RunOutcome::Kind::Cancelled);
    CHECK(o.report.proposal.steps.empty());
    return 0;
}

int test_a_crash_without_a_report_is_interrupted() {
    Dir d;
    std::string why;
    auto runner = make_process_runner(d.script("crash.sh", "kill -9 $$"), why);
    CHECK(runner && runner->start(request(), why));
    RunProgress p;
    RunOutcome o;
    CHECK(finish(*runner, p, o) && o.kind == RunOutcome::Kind::Interrupted);
    return 0;
}

int test_exit_zero_with_no_report_is_interrupted() {
    Dir d;
    std::string why;
    auto runner = make_process_runner(d.script("nothing.sh", "exit 0"), why);
    CHECK(runner && runner->start(request(), why));
    RunProgress p;
    RunOutcome o;
    CHECK(finish(*runner, p, o) && o.kind == RunOutcome::Kind::Interrupted);
    return 0;
}

int test_an_unreadable_report_is_a_failure_not_a_guess() {
    Dir d;
    std::string why;
    auto runner = make_process_runner(d.script("bad.sh", "echo '{\"pass\":\"tonematch\"}' > \"$out\""), why);
    CHECK(runner && runner->start(request(), why));
    RunProgress p;
    RunOutcome o;
    CHECK(finish(*runner, p, o));
    CHECK(o.kind == RunOutcome::Kind::Failed);
    CHECK(!o.message.empty());
    return 0;
}

int test_a_missing_analyzer_refuses() {
    std::string why;
    CHECK(make_process_runner("/no/such/sonora-analyze", why) == nullptr);
    CHECK(why.find("not found") != std::string::npos);
    return 0;
}

int test_the_model_runs_against_the_fake_runner() {
    ToneMatchModel m(config());
    make_ready(m);
    FakeToneMatchRunner fake;
    RunProgress step;
    step.known = true;
    step.evaluation = 10;
    step.budget = 400;
    fake.steps.push_back(step);
    fake.outcome = report_outcome(make_report(guitar_residuals(0.5), true));
    ToneMatchRequest req;
    CHECK(m.make_request(req));
    std::string why;
    CHECK(fake.start(req, why));
    m.begin_run();
    RunProgress p;
    RunOutcome o;
    CHECK(!fake.poll(p, o));
    m.on_progress(p);
    CHECK(m.view().evaluation == 10);
    CHECK(fake.poll(p, o));
    m.finish(o);
    CHECK(m.state() == State::Matched);
    CHECK(fake.last_request.region_end_s == 20.0);
    return 0;
}

}  // namespace

int main() {
    int rc = 0;
    rc |= test_arguments();
    rc |= test_progress_lines();
    rc |= test_a_report_ends_the_run();
    rc |= test_the_analyzers_own_failure_is_shown();
    rc |= test_exit_130_is_cancelled();
    rc |= test_stop_ends_the_process_and_keeps_nothing();
    rc |= test_a_crash_without_a_report_is_interrupted();
    rc |= test_exit_zero_with_no_report_is_interrupted();
    rc |= test_an_unreadable_report_is_a_failure_not_a_guess();
    rc |= test_a_missing_analyzer_refuses();
    rc |= test_the_model_runs_against_the_fake_runner();
    if (!rc) std::puts("ui_tone_match runner: ok");
    return rc;
}
