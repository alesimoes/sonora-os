// SPDX-License-Identifier: GPL-3.0-or-later
//
// Running the analyzer as a separate process: the manifest, the argument
// list, the progress lines, and every way a run ends (report, cancel, the
// analyzer's own failure, a crash before a report). The analyzer is a small
// shell script that plays each ending, so no real analysis runs here.
#include <sys/stat.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <thread>

#include "mix_balance_test_support.h"
#include "sonora/ui_mix_balance/mix_balance_fakes.h"

using namespace sonora::ui_mix_balance;
using namespace sonora::ui_mix_balance::test;
namespace fs = std::filesystem;

namespace {

struct Dir {
    fs::path path;
    Dir() {
        std::error_code ec;
        path = fs::temp_directory_path(ec) / ("sonora-mb-test-" + std::to_string(::getpid()));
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

MixRequest request() {
    MixRequest r;
    r.tracks = {{"3", "/render/a \"quoted\".wav", "Bass \"B\"", "other", false, -0.25},
                {"7", "/render/b.wav", "Lead", "other", true, -140.0}};
    r.target = "rock";
    return r;
}

bool finish(MixRunner& r, RunProgress& p, RunOutcome& o) {
    for (int i = 0; i < 50'000'000; ++i) {  // bounded by progress, never a clock
        if (r.poll(p, o)) return true;
        std::this_thread::yield();
    }
    return false;
}

int test_manifest_is_the_analyzers_document() {
    CHECK_EQ_STR(manifest_json(request()),
                 "{\"tracks\": [{\"id\": \"3\", \"file\": \"/render/a \\\"quoted\\\".wav\", \"name\": \"Bass \\\"B\\\"\", "
                 "\"role\": \"other\", \"gain_db\": -0.250, \"leader\": false}, {\"id\": \"7\", "
                 "\"file\": \"/render/b.wav\", \"name\": \"Lead\", \"role\": \"other\", \"gain_db\": -140.000, "
                 "\"leader\": true}]}\n");
    return 0;
}

int test_arguments() {
    MixRequest r = request();
    std::vector<std::string> want = {"mixbalance", "--tracks", "/tmp/m.json", "--target", "rock", "--out", "/tmp/r.json"};
    CHECK(mixbalance_args(r, "/tmp/m.json", "/tmp/r.json") == want);
    r.have_region = true;
    r.region_start_s = 12.0;
    r.region_end_s = 72.5;
    want = {"mixbalance", "--tracks", "/tmp/m.json", "--target", "rock", "--region", "12.000:72.500", "--out", "/tmp/r.json"};
    CHECK(mixbalance_args(r, "/tmp/m.json", "/tmp/r.json") == want);
    r.reference_path = "/refs/my reference.wav";  // --target and --reference exclude each other
    want = {"mixbalance", "--tracks", "/tmp/m.json", "--reference", "/refs/my reference.wav",
            "--region", "12.000:72.500", "--out", "/tmp/r.json"};
    CHECK(mixbalance_args(r, "/tmp/m.json", "/tmp/r.json") == want);
    return 0;
}

int test_progress_lines() {
    int s = -1;
    CHECK(parse_progress_line("mixbalance: step 12, summed residual 3.41", s) && s == 12);
    CHECK(!parse_progress_line("mixbalance: step x", s));
    CHECK(!parse_progress_line("loading the tracks", s));
    return 0;
}

int test_a_report_ends_the_run() {
    Dir d;
    std::string json, err;
    CHECK(sonora::analyze::write_mix_balance_report(report(), json, err));
    const std::string fixture = d.file("report.json", json);
    const std::string exe = d.script("ok.sh", "echo 'mixbalance: step 3, summed residual 1.0' >&2\ncp '" + fixture + "' \"$out\"");
    std::string why;
    auto runner = make_process_runner(exe, why);
    CHECK(runner != nullptr);
    CHECK(runner->start(request(), why));
    RunProgress p;
    RunOutcome o;
    CHECK(finish(*runner, p, o));
    CHECK(o.kind == RunOutcome::Kind::Report);
    CHECK(o.report.proposal.tracks.size() == 1 && o.report.target == "rock");
    CHECK(p.known && p.step == 3);
    return 0;
}

int test_the_manifest_reaches_the_analyzer() {
    Dir d;
    const fs::path seen = d.path / "seen.json";
    std::string why;
    // The script copies the file --tracks names; the runner removes its own.
    auto runner = make_process_runner(
        d.script("m.sh", "while [ $# -gt 0 ]; do [ \"$1\" = --tracks ] && cp \"$2\" '" + seen.string() + "'; shift; done\nexit 1"), why);
    CHECK(runner && runner->start(request(), why));
    RunProgress p;
    RunOutcome o;
    CHECK(finish(*runner, p, o));
    std::ifstream in(seen);
    std::string text((std::istreambuf_iterator<char>(in)), {});
    CHECK_EQ_STR(text, manifest_json(request()));
    return 0;
}

int test_the_analyzers_own_failure_is_shown() {
    Dir d;
    std::string why;
    auto runner = make_process_runner(d.script("fail.sh", "echo 'sonora-analyze: a track is silent' >&2\nexit 1"), why);
    CHECK(runner && runner->start(request(), why));
    RunProgress p;
    RunOutcome o;
    CHECK(finish(*runner, p, o));
    CHECK(o.kind == RunOutcome::Kind::Failed);
    CHECK_EQ_STR(o.message, "sonora-analyze: a track is silent");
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
    CHECK(o.kind == RunOutcome::Kind::Cancelled && o.report.proposal.empty());
    return 0;
}

int test_a_crash_or_no_report_is_interrupted() {
    Dir d;
    std::string why;
    for (const char* body : {"kill -9 $$", "exit 0"}) {
        auto runner = make_process_runner(d.script("x.sh", body), why);
        CHECK(runner && runner->start(request(), why));
        RunProgress p;
        RunOutcome o;
        CHECK(finish(*runner, p, o) && o.kind == RunOutcome::Kind::Interrupted);
    }
    return 0;
}

int test_an_unreadable_report_is_a_failure_not_a_guess() {
    Dir d;
    std::string why;
    auto runner = make_process_runner(d.script("bad.sh", "echo '{\"pass\":\"mixbalance\"}' > \"$out\""), why);
    CHECK(runner && runner->start(request(), why));
    RunProgress p;
    RunOutcome o;
    CHECK(finish(*runner, p, o));
    CHECK(o.kind == RunOutcome::Kind::Failed && !o.message.empty());
    return 0;
}

int test_a_missing_analyzer_refuses() {
    std::string why;
    CHECK(make_process_runner("/no/such/sonora-analyze", why) == nullptr);
    CHECK(why.find("not found") != std::string::npos);
    return 0;
}

int test_the_model_runs_against_the_fakes() {
    Config c = config();
    c.tracks[1].gain_db = -7.5;
    MixBalanceModel m(c);
    m.toggle_leader("1");
    m.set_region(30.0, 90.0);
    MixRequest req;
    CHECK(m.make_request(req));
    CHECK(req.tracks.size() == 3 && req.tracks[0].leader && req.target == "auto");
    // The fader and bus gains reach the manifest: the renders are pre-fader.
    CHECK(req.tracks[1].gain_db == -7.5 && req.tracks[0].gain_db == 0.0);
    CHECK(req.have_region && req.region_start_s == 30.0 && req.region_end_s == 90.0);
    FakeTrackRenderer renderer;
    std::string err;
    CHECK(renderer.start({"1", "2", "3"}, err));
    std::map<std::string, std::string> files;
    CHECK(renderer.poll(files, err) == TrackRenderer::Status::Running);
    CHECK(renderer.poll(files, err) == TrackRenderer::Status::Done && files["2"] == "/render/track-2.wav");
    FakeMixRunner runner;
    RunProgress step;
    step.known = true;
    step.step = 5;
    runner.steps.push_back(step);
    runner.outcome = outcome(report());
    CHECK(runner.start(req, err));
    m.begin_run();
    RunProgress p;
    RunOutcome o;
    CHECK(!runner.poll(p, o));
    m.on_progress(p);
    CHECK_EQ_STR(m.view().progress_text, "Step 5");
    CHECK(runner.poll(p, o));
    m.finish(o);
    CHECK(m.state() == State::Balanced);
    return 0;
}

}  // namespace

int main() {
    int rc = 0;
    rc |= test_manifest_is_the_analyzers_document();
    rc |= test_arguments();
    rc |= test_progress_lines();
    rc |= test_a_report_ends_the_run();
    rc |= test_the_manifest_reaches_the_analyzer();
    rc |= test_the_analyzers_own_failure_is_shown();
    rc |= test_exit_130_is_cancelled();
    rc |= test_stop_ends_the_process_and_keeps_nothing();
    rc |= test_a_crash_or_no_report_is_interrupted();
    rc |= test_an_unreadable_report_is_a_failure_not_a_guess();
    rc |= test_a_missing_analyzer_refuses();
    rc |= test_the_model_runs_against_the_fakes();
    if (!rc) std::puts("ui_mix_balance runner: ok");
    return rc;
}
