// SPDX-License-Identifier: GPL-3.0-or-later
//
// `sonora-analyze master` as a separate process: every way a run ends (report,
// cancel, the analyzer's own failure, a crash before a report), that its
// scratch files go with the runner, and that a scripted runner drives the
// model through a whole pass. The analyzer is a small shell script that plays
// each ending, so no real analysis runs here.
#include <sys/stat.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <thread>

#include "master_test_support.h"

using namespace sonora::ui_master::test;
namespace fs = std::filesystem;

namespace {

struct Dir {
    fs::path path;
    Dir() {
        std::error_code ec;
        path = fs::temp_directory_path(ec) / ("sonora-master-test-" + std::to_string(::getpid()));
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

MasterRequest request() {
    MasterRequest r;
    r.mix_path = "/mixes/my mix.wav";
    return r;
}

// Polls until the run ends; the bound is progress (a count of polls), never a
// clock, and the process ends by itself.
bool finish(MasterRunner& r, RunProgress& p, RunOutcome& o) {
    for (int i = 0; i < 50'000'000; ++i) {
        if (r.poll(p, o)) return true;
        std::this_thread::yield();
    }
    return false;
}

std::size_t scratch_files() {
    std::size_t n = 0;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(fs::temp_directory_path(ec), ec))
        if (e.path().filename().string().rfind("sonora-master-", 0) == 0 &&
            e.path().filename().string().rfind("sonora-master-test-", 0) != 0)
            ++n;
    return n;
}

int a_report_ends_the_run() {
    Dir d;
    std::string json, err;
    CHECK(analyze::master_report_to_json(matched_report(), json, err));
    const std::string fixture = d.file("report.json", json);
    const std::string exe = d.script(
        "ok.sh", "echo 'master: evaluation 41 of 300, best cost 2.00' >&2\ncp '" + fixture + "' \"$out\"");
    std::string why;
    auto runner = make_process_runner(exe, why);
    CHECK(runner != nullptr);
    CHECK(runner->start(request(), why));
    RunProgress p;
    RunOutcome o;
    CHECK(finish(*runner, p, o));
    CHECK(o.kind == RunOutcome::Kind::Report);
    CHECK(o.report.proposal.steps.size() == 4 && o.report.target.lufs == -12.0);
    CHECK(p.known && p.evaluation == 41 && p.budget == 300);
    return 0;
}

int the_analyzers_own_failure_is_shown() {
    Dir d;
    std::string why;
    auto runner = make_process_runner(
        d.script("fail.sh", "echo 'sonora-analyze: /mixes/my mix.wav: read error' >&2\nexit 1"), why);
    CHECK(runner && runner->start(request(), why));
    RunProgress p;
    RunOutcome o;
    CHECK(finish(*runner, p, o));
    CHECK(o.kind == RunOutcome::Kind::Failed);
    CHECK_EQ_STR(o.message, "sonora-analyze: /mixes/my mix.wav: read error");
    return 0;
}

int exit_130_is_cancelled() {
    Dir d;
    std::string why;
    auto runner = make_process_runner(d.script("c.sh", "exit 130"), why);
    CHECK(runner && runner->start(request(), why));
    RunProgress p;
    RunOutcome o;
    CHECK(finish(*runner, p, o) && o.kind == RunOutcome::Kind::Cancelled);
    return 0;
}

int stop_ends_the_process_and_keeps_nothing() {
    Dir d;
    std::string why;
    const std::size_t before = scratch_files();
    {
        auto runner = make_process_runner(d.script("slow.sh", "exec sleep 600"), why);
        CHECK(runner && runner->start(request(), why));
        runner->cancel();
        RunProgress p;
        RunOutcome o;
        CHECK(finish(*runner, p, o));
        CHECK(o.kind == RunOutcome::Kind::Cancelled);
        CHECK(o.report.proposal.steps.empty());
    }
    CHECK(scratch_files() == before);  // the stderr and report files went with the runner
    return 0;
}

int a_crash_or_an_empty_exit_is_interrupted() {
    Dir d;
    std::string why;
    auto crash = make_process_runner(d.script("crash.sh", "kill -9 $$"), why);
    CHECK(crash && crash->start(request(), why));
    RunProgress p;
    RunOutcome o;
    CHECK(finish(*crash, p, o) && o.kind == RunOutcome::Kind::Interrupted);

    auto nothing = make_process_runner(d.script("nothing.sh", "exit 0"), why);
    CHECK(nothing && nothing->start(request(), why));
    CHECK(finish(*nothing, p, o) && o.kind == RunOutcome::Kind::Interrupted);
    return 0;
}

int an_unreadable_report_is_a_failure_not_a_guess() {
    Dir d;
    std::string why;
    auto runner = make_process_runner(d.script("bad.sh", "echo '{\"schema\":1}' > \"$out\""), why);
    CHECK(runner && runner->start(request(), why));
    RunProgress p;
    RunOutcome o;
    CHECK(finish(*runner, p, o));
    CHECK(o.kind == RunOutcome::Kind::Failed && !o.message.empty());
    return 0;
}

int a_missing_analyzer_refuses() {
    std::string why;
    CHECK(make_process_runner("/no/such/sonora-analyze", why) == nullptr);
    CHECK(why.find("not found") != std::string::npos);
    return 0;
}

int the_model_runs_against_the_fake_runner() {
    MasterModel m = ready_model();
    FakeRunner fake;
    RunProgress step;
    step.known = true;
    step.evaluation = 10;
    step.budget = 300;
    fake.steps.push_back(step);
    fake.outcome = report_outcome(matched_report());
    MasterRequest req;
    CHECK(m.make_request(req));
    std::string why;
    CHECK(fake.start(req, why));
    m.begin_run();
    RunProgress p;
    RunOutcome o;
    CHECK(!fake.poll(p, o));
    m.on_progress(p);
    CHECK(m.view().evaluation == 10 && m.view().phase == 2);
    CHECK(fake.poll(p, o));
    m.finish(o);
    CHECK(m.state() == State::Matched);
    CHECK(fake.last.mix_path == "/mix/mix.wav" && fake.last.target.lufs == -12.0);

    // Stop: the fake ends with Cancelled and the model keeps nothing.
    fake.start(req, why);
    m.begin_run();
    fake.cancel();
    CHECK(fake.poll(p, o) && o.kind == RunOutcome::Kind::Cancelled);
    m.finish(o);
    CHECK(m.state() == State::Cancelled && !m.has_result());
    return 0;
}

}  // namespace

int main() {
    int rc = 0;
    rc |= a_report_ends_the_run();
    rc |= the_analyzers_own_failure_is_shown();
    rc |= exit_130_is_cancelled();
    rc |= stop_ends_the_process_and_keeps_nothing();
    rc |= a_crash_or_an_empty_exit_is_interrupted();
    rc |= an_unreadable_report_is_a_failure_not_a_guess();
    rc |= a_missing_analyzer_refuses();
    rc |= the_model_runs_against_the_fake_runner();
    if (!rc) std::puts("test_ui_master_assistant_runner: all passed");
    return rc;
}
