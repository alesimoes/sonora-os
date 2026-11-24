// SPDX-License-Identifier: GPL-3.0-or-later
//
// Running `sonora-analyze tonematch-drum` as a process: the argument list,
// the progress lines, the files a finished run leaves, and every way a run
// ends. The analyzer is a small shell script that plays each ending.
#include <sys/stat.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <thread>

#include "sonora/json/json.h"
#include "sonora/ui_tone_match/drum_fakes.h"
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
        path = fs::temp_directory_path(ec) / ("sonora-drum-test-" + std::to_string(::getpid()));
        fs::create_directories(path / "tonematch", ec);
    }
    ~Dir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    std::string file(const fs::path& rel, const std::string& text) const {
        const fs::path p = path / rel;
        std::ofstream(p) << text;
        return p.string();
    }
    // A script that records the session dir and the --out path from its argv.
    std::string script(const char* name, const std::string& body) const {
        const fs::path p = path / name;
        std::ofstream(p) << "#!/bin/sh\nwhile [ $# -gt 0 ]; do case \"$1\" in --session) session=\"$2\";; --out) out=\"$2\";; esac; shift; done\n"
                         << body << "\n";
        ::chmod(p.c_str(), 0755);
        return p.string();
    }
};

DrumRequest request() {
    DrumRequest r;
    r.reference_path = "/refs/my reference.wav";
    r.track_path = "/takes/kick.wav";
    r.region_start_s = 5.0;
    r.region_end_s = 25.5;
    return r;
}

bool finish(DrumRunner& r, DrumProgress& p, DrumOutcome& o) {
    for (int i = 0; i < 50'000'000; ++i) {
        if (r.poll(p, o)) return true;
        std::this_thread::yield();
    }
    return false;
}

// Writes the three session files and the report a finished run leaves.
bool write_fixture(const Dir& d, const DrumOutcome& o, std::string& report_text) {
    std::string chain, err;
    if (!sonora::json::write(analyze::chain_proposal_json(o.result.chain), chain, err)) return false;
    d.file("tonematch/drum_chain.json", chain);
    d.file("tonematch/owner_hits.json", analyze::format_hit_map(o.result.owner_hits));
    d.file("tonematch/reference_hits.json", analyze::format_hit_map(o.result.reference_hits));
    report_text = analyze::format_drum_report(o.result.report);
    return !report_text.empty();
}

int test_arguments() {
    const auto a = drum_args(request(), "/tmp/s", "/tmp/r.json");
    const std::vector<std::string> want = {"tonematch-drum", "/refs/my reference.wav", "--class", "kick", "--region",
                                           "5.000:25.500", "--track", "/takes/kick.wav", "--mode", "auto",
                                           "--isolate", "hpss", "--budget", "fast", "--good-enough", "on",
                                           "--session", "/tmp/s", "--out", "/tmp/r.json"};
    CHECK(a == want);
    DrumRequest r = request();
    r.cls = analyze::InstrumentClass::Snare;
    r.force_mix = true;
    r.good_enough = false;
    r.budget = analyze::FitBudget::Best;
    const auto b = drum_args(r, "s", "o");
    CHECK(b[3] == "snare" && b[9] == "mix" && b[13] == "best" && b[15] == "off");
    r.force_mix = false;
    r.force_isolated = true;
    CHECK(drum_args(r, "s", "o")[9] == "isolated");
    return 0;
}

int test_progress_lines() {
    analyze::TrainerProgress t;
    t.phase = analyze::FitPhase::Baseline;
    t.step = 31;
    t.total_steps = 200;
    t.scores = {{"attack.rise_ms", 0.8f}, {"decay.t20_ms", 2.5f}, {"nodot", 1.0f}};
    DrumProgress p;
    CHECK(parse_drum_progress_line(analyze::format_progress_line(t), p));
    CHECK(p.known && p.evaluation == 31 && p.budget == 200 && p.best.size() == 2);
    CHECK(p.best[0].family == "attack" && p.best[0].value == "rise_ms" && p.best[0].verdict == analyze::Verdict::Green);
    CHECK(p.best[1].verdict == analyze::Verdict::Red);
    CHECK(!parse_drum_progress_line("tonematch-drum: mix: reference isolated (hpss)", p));
    t.phase = analyze::FitPhase::Fitting;  // the baseline engine has no other phase
    CHECK(!parse_drum_progress_line(analyze::format_progress_line(t), p));
    return 0;
}

int test_load_reads_what_the_command_wrote() {
    Dir d;
    const DrumOutcome o = drum_report_outcome(analyze::InstrumentClass::Kick, 0.5);
    std::string text;
    CHECK(write_fixture(d, o, text));
    const std::string report = d.file("report.json", text);
    DrumResult r;
    std::string err;
    CHECK(load_drum_result(report, d.path.string(), r, err));
    CHECK(r.chain.steps.size() == 6 && r.owner_hits.used() == 8 && r.reference_hits.hits.size() == 9);
    // A missing file refuses the whole result: never a half one.
    fs::remove(d.path / "tonematch" / "owner_hits.json");
    DrumResult q;
    CHECK(!load_drum_result(report, d.path.string(), q, err) && err.find("hit map of your track") != std::string::npos);
    CHECK(q.chain.steps.empty());
    return 0;
}

int test_a_report_ends_the_run() {
    Dir d;
    std::string text;
    CHECK(write_fixture(d, drum_report_outcome(analyze::InstrumentClass::Snare, 0.5), text));
    const std::string fixture = d.file("fixture.json", text);
    const std::string exe = d.script("ok.sh", "echo 'tonematch-drum: reading' >&2\ncp '" + fixture + "' \"$out\"\n"
                                              "mkdir -p \"$session/tonematch\"\ncp '" + (d.path / "tonematch").string() +
                                              "'/*.json \"$session/tonematch/\"");
    std::string why;
    auto runner = make_drum_process_runner(exe, why);
    CHECK(runner != nullptr && runner->start(request(), why));
    DrumProgress p;
    DrumOutcome o;
    CHECK(finish(*runner, p, o));
    CHECK(o.kind == DrumOutcome::Kind::Report);
    CHECK(o.result.chain.steps.size() == 6);
    return 0;
}

int test_failure_says_the_analyzers_sentence() {
    Dir d;
    const std::string exe = d.script(
        "fail.sh", "echo 'tonematch-drum: mix: reference isolated (hpss)' >&2\n"
                   "echo 'sonora-analyze: too few clean hits in your track (2 of 4 needed): pick another region' >&2\nexit 1");
    std::string why;
    auto runner = make_drum_process_runner(exe, why);
    CHECK(runner != nullptr && runner->start(request(), why));
    DrumProgress p;
    DrumOutcome o;
    CHECK(finish(*runner, p, o));
    CHECK(o.kind == DrumOutcome::Kind::Failed);
    CHECK_EQ_STR(o.message, "too few clean hits in your track (2 of 4 needed): pick another region");
    return 0;
}

int test_endings() {
    Dir d;
    std::string why;
    DrumProgress p;
    DrumOutcome o;
    auto cancelled = make_drum_process_runner(d.script("c.sh", "exit 130"), why);
    CHECK(cancelled && cancelled->start(request(), why) && finish(*cancelled, p, o));
    CHECK(o.kind == DrumOutcome::Kind::Cancelled);
    auto empty = make_drum_process_runner(d.script("e.sh", "exit 0"), why);  // no report written
    CHECK(empty && empty->start(request(), why) && finish(*empty, p, o));
    CHECK(o.kind == DrumOutcome::Kind::Interrupted);
    auto crash = make_drum_process_runner(d.script("k.sh", "kill -9 $$"), why);
    CHECK(crash && crash->start(request(), why) && finish(*crash, p, o));
    CHECK(o.kind == DrumOutcome::Kind::Interrupted);
    CHECK(make_drum_process_runner((d.path / "missing").string(), why) == nullptr);
    return 0;
}

int test_fake_runner_plays_its_script() {
    FakeDrumRunner f;
    f.outcome = drum_report_outcome(analyze::InstrumentClass::Kick, 0.5);
    DrumProgress step;
    step.known = true;
    f.steps.push_back(step);
    std::string err;
    CHECK(f.start(request(), err));
    DrumProgress p;
    DrumOutcome o;
    CHECK(!f.poll(p, o) && p.known);
    f.cancel();
    CHECK(f.poll(p, o) && o.kind == DrumOutcome::Kind::Cancelled);
    return 0;
}

}  // namespace

int main() {
    int rc = 0;
    rc |= test_arguments();
    rc |= test_progress_lines();
    rc |= test_load_reads_what_the_command_wrote();
    rc |= test_a_report_ends_the_run();
    rc |= test_failure_says_the_analyzers_sentence();
    rc |= test_endings();
    rc |= test_fake_runner_plays_its_script();
    if (!rc) std::puts("ui_tone_match drum runner: ok");
    return rc;
}
