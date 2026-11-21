// SPDX-License-Identifier: GPL-3.0-or-later
//
// Running `sonora-analyze tonematch-drum` as a separate process: the argument
// list, the progress lines (phase, step, no clock), and every way a run ends
// (report with its two sibling files, cancel, the analyzer's own failure, a
// crash before a report). The analyzer is a small shell script that plays
// each ending, so no real analysis runs here. Also the hit set handed back.
#include <sys/stat.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <thread>

#include "sonora/analyze/chain_proposal.h"
#include "sonora/ui_tone_match/drum_fakes.h"
#include "sonora/ui_tone_match/drum_hits.h"
#include "sonora/ui_tone_match/drum_model.h"
#include "tone_match_test_support.h"

using namespace sonora::ui_tone_match;
namespace analyze = sonora::analyze;
namespace td = sonora::tonematch_drum;
namespace fs = std::filesystem;

namespace {

struct Dir {
    fs::path path;
    Dir() {
        std::error_code ec;
        path = fs::temp_directory_path(ec) / ("sonora-tmdrum-test-" + std::to_string(::getpid()));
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

DrumRequest request() {
    DrumRequest r;
    r.reference_path = "/refs/my reference.wav";
    r.track_path = "/takes/kick.wav";
    r.region_start_s = 5.0;
    r.region_end_s = 25.5;
    r.source_start_s = 42.1;
    r.source_end_s = 62.1;
    return r;
}

// Polls until the run ends; the bound is progress (a count of polls), never
// a clock, and the process ends by itself.
bool finish(DrumRunner& r, DrumRunProgress& p, DrumRunOutcome& o) {
    for (int i = 0; i < 50'000'000; ++i) {
        if (r.poll(p, o)) return true;
        std::this_thread::yield();
    }
    return false;
}

std::string report_text(const analyze::TonematchDrumReport& rep) { return analyze::format_drum_report(rep); }

std::string chain_text() {
    std::string text, err;
    sonora::json::write(analyze::chain_proposal_json(fake_native_drum_chain()), text, err);
    return text;
}

int test_arguments() {
    const auto a = tonematch_drum_args(request(), "/tmp/r.json");
    const std::vector<std::string> want = {"tonematch-drum", "/refs/my reference.wav", "--class", "kick", "--region",
                                           "5.000:25.500", "--track", "/takes/kick.wav", "--track-region",
                                           "42.100:62.100", "--mode", "auto", "--isolate", "hpss", "--budget", "fast",
                                           "--good-enough", "on", "--out", "/tmp/r.json"};
    CHECK(a == want);  // the reference path goes through untouched; no --voice: Voice is reserved
    DrumRequest r = request();
    r.cls = analyze::InstrumentClass::Snare;
    r.mode = DrumCase::Capture;
    r.print_path = "/p/print.wav";
    r.isolate = analyze::IsolateMode::None;
    r.good_enough = false;
    r.hits_path = "/tmp/hits.json";
    r.session_dir = "/sessions/s1";
    const auto b = tonematch_drum_args(r, "x");
    auto at = [&](const char* flag) {
        for (std::size_t i = 0; i + 1 < b.size(); ++i)
            if (b[i] == flag) return b[i + 1];
        return std::string("<missing>");
    };
    CHECK(at("--class") == "snare" && at("--print") == "/p/print.wav" && at("--mode") == "capture");
    CHECK(at("--isolate") == "none" && at("--good-enough") == "off" && at("--hits") == "/tmp/hits.json");
    CHECK(at("--session") == "/sessions/s1" && b.back() == "x");
    for (const auto& s : a) CHECK(s != "--hits" && s != "--print" && s != "--session");  // only when asked
    return 0;
}

int test_a_report_with_its_state_ends_the_run() {
    Dir d;
    const DrumRunOutcome fixture = fake_drum_outcome();
    const std::string report = d.file("report.json", report_text(fixture.report));
    const std::string state = d.file("state.json", td::format_state(*fixture.state));
    const std::string chain = d.file("chain.json", chain_text());
    std::string line;
    analyze::TrainerProgress tp;
    tp.phase = analyze::FitPhase::Timbre;
    tp.step = 3;
    tp.total_steps = 8;
    tp.has_loss = true;
    tp.loss = 0.25f;
    tp.scores = {{"attack_ms", 0.8f}};
    line = analyze::format_progress_line(tp);
    const std::string progress = d.file("progress.txt", line + "\n");
    const std::string exe = d.script("ok.sh", "cat '" + progress + "'\ncp '" + report + "' \"$out\"\ncp '" + state +
                                                 "' \"$(dirname \"$out\")/plugin_state.json\"\ncp '" + chain +
                                                 "' \"$(dirname \"$out\")/native_chain.json\"");
    std::string why;
    auto runner = make_drum_process_runner(exe, why);
    CHECK(runner != nullptr);
    CHECK(runner->start(request(), why));
    DrumRunProgress p;
    DrumRunOutcome o;
    CHECK(finish(*runner, p, o));
    CHECK(o.kind == DrumRunOutcome::Kind::Report);
    CHECK(o.state.has_value() && o.state->at(td::Param::CompRatio) == 4.0f);
    CHECK(o.native_chain.has_value() && o.native_chain->steps.size() == kNativeChainSteps);
    CHECK(o.report.hits_used == analyze::kDefaultCleanHits && !o.report.has_voice);
    CHECK(p.known && p.line.phase == analyze::FitPhase::Timbre && p.line.step == 3 && p.line.total_steps == 8);
    return 0;
}

int test_a_report_without_the_plugin_state_is_a_failure_not_half_a_result() {
    Dir d;
    const std::string report = d.file("report.json", report_text(fake_drum_outcome().report));
    std::string why;
    auto runner = make_drum_process_runner(d.script("nostate.sh", "cp '" + report + "' \"$out\""), why);
    CHECK(runner && runner->start(request(), why));
    DrumRunProgress p;
    DrumRunOutcome o;
    CHECK(finish(*runner, p, o));
    CHECK(o.kind == DrumRunOutcome::Kind::Failed);
    CHECK_EQ_STR(o.message, "the analyzer wrote a report but no plugin state");
    return 0;
}

int test_a_state_the_plugin_would_refuse_is_a_failure() {
    Dir d;
    const DrumRunOutcome fixture = fake_drum_outcome();
    const std::string report = d.file("report.json", report_text(fixture.report));
    const std::string bad = d.file("state.json", "{\"version\": 1, \"class\": \"kick\", \"params\": {\"warp\": 1}}");
    std::string why;
    auto runner = make_drum_process_runner(
        d.script("badstate.sh", "cp '" + report + "' \"$out\"\ncp '" + bad + "' \"$(dirname \"$out\")/plugin_state.json\""),
        why);
    CHECK(runner && runner->start(request(), why));
    DrumRunProgress p;
    DrumRunOutcome o;
    CHECK(finish(*runner, p, o));
    CHECK(o.kind == DrumRunOutcome::Kind::Failed && o.message.rfind("plugin state:", 0) == 0);
    return 0;
}

int test_the_analyzers_own_failure_is_shown() {
    Dir d;
    std::string why;
    auto runner = make_drum_process_runner(
        d.script("fail.sh", "echo 'tonematch-drum: too few clean hits: 3 of 4 needed' >&2\nexit 1"), why);
    CHECK(runner && runner->start(request(), why));
    DrumRunProgress p;
    DrumRunOutcome o;
    CHECK(finish(*runner, p, o));
    CHECK(o.kind == DrumRunOutcome::Kind::Failed);
    CHECK_EQ_STR(o.message, "tonematch-drum: too few clean hits: 3 of 4 needed");
    // ... and the window turns it into its own sentence, with the count.
    DrumConfig c;
    c.free_slots = 4;
    DrumMatchModel m(c);
    m.load_reference(test::make_ref(60.0, 48000.0, 0.01, 0.0, 20.0));
    m.use_region();
    m.set_source("/takes/kick.wav", 0.0, 20.0);
    m.begin_run();
    m.finish(o);
    CHECK_EQ_STR(m.view().status, "Too few clean hits: 3 of 4 needed. Pick another region.");
    return 0;
}

int test_exit_130_and_a_crash_and_nothing() {
    Dir d;
    std::string why;
    DrumRunProgress p;
    DrumRunOutcome o;
    auto cancelled = make_drum_process_runner(d.script("c.sh", "exit 130"), why);
    CHECK(cancelled && cancelled->start(request(), why) && finish(*cancelled, p, o));
    CHECK(o.kind == DrumRunOutcome::Kind::Cancelled);
    auto crash = make_drum_process_runner(d.script("crash.sh", "kill -9 $$"), why);
    CHECK(crash && crash->start(request(), why) && finish(*crash, p, o));
    CHECK(o.kind == DrumRunOutcome::Kind::Interrupted);
    auto nothing = make_drum_process_runner(d.script("nothing.sh", "exit 0"), why);
    CHECK(nothing && nothing->start(request(), why) && finish(*nothing, p, o));
    CHECK(o.kind == DrumRunOutcome::Kind::Interrupted);
    return 0;
}

int test_stop_ends_the_process_and_keeps_nothing() {
    Dir d;
    std::string why;
    auto runner = make_drum_process_runner(d.script("slow.sh", "exec sleep 600"), why);
    CHECK(runner && runner->start(request(), why));
    runner->cancel();
    DrumRunProgress p;
    DrumRunOutcome o;
    CHECK(finish(*runner, p, o));
    CHECK(o.kind == DrumRunOutcome::Kind::Cancelled);
    CHECK(!o.state.has_value() && !o.native_chain.has_value());
    return 0;
}

int test_an_unreadable_report_is_a_failure_not_a_guess() {
    Dir d;
    std::string why;
    auto runner = make_drum_process_runner(d.script("bad.sh", "echo '{\"schema\":1}' > \"$out\""), why);
    CHECK(runner && runner->start(request(), why));
    DrumRunProgress p;
    DrumRunOutcome o;
    CHECK(finish(*runner, p, o));
    CHECK(o.kind == DrumRunOutcome::Kind::Failed && !o.message.empty());
    return 0;
}

int test_a_missing_analyzer_refuses() {
    std::string why;
    CHECK(make_drum_process_runner("/no/such/sonora-analyze", why) == nullptr);
    CHECK(why.find("not found") != std::string::npos);
    return 0;
}

int test_the_hit_set_is_handed_back_as_a_hit_map() {
    Dir d;
    analyze::HitMap map = analyze::fakes::fake_hit_map(analyze::InstrumentClass::Kick, 8);
    map.hits[0].used = false;
    map.hits[0].reason = "excluded by you";
    const std::string path = (d.path / "hits.json").string();
    std::string error;
    CHECK(write_hits_file(map, path, error));
    std::ifstream in(path);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    analyze::HitMap back;
    CHECK(analyze::parse_hit_map(text, back).empty());  // the analyzer's own reader accepts it
    CHECK(back.hits.size() == map.hits.size() && !back.hits[0].used && back.hits[0].reason == "excluded by you");
    CHECK(!write_hits_file(map, "/no/such/dir/hits.json", error) && !error.empty());
    return 0;
}

int test_a_hit_finder_needs_an_extractor_and_a_readable_region() {
    const HitFinder none = make_hit_finder(nullptr);
    analyze::HitMap out;
    std::string error;
    CHECK(!none("/x.wav", 0.0, 10.0, analyze::InstrumentClass::Kick, out, error));
    CHECK_EQ_STR(error, "hits: no hit extractor is installed");
    const HitFinder f = make_hit_finder(std::make_shared<analyze::fakes::FakeHitExtractor>());
    CHECK(!f("/no/such/file.wav", 0.0, 10.0, analyze::InstrumentClass::Kick, out, error));
    CHECK(!error.empty());
    return 0;
}

int test_the_model_runs_against_the_fake_runner() {
    DrumConfig c;
    c.free_slots = 4;
    DrumMatchModel m(c);
    m.load_reference(test::make_ref(60.0, 48000.0, 0.01, 0.0, 20.0));
    m.use_region();
    m.set_source("/takes/kick.wav", 42.1, 20.0);
    FakeDrumRunner fake;
    fake.steps.push_back(fake_drum_progress(analyze::FitPhase::Shape, 2, 8));
    fake.outcome = fake_drum_outcome();
    DrumRequest req;
    CHECK(m.make_request(req));
    std::string why;
    CHECK(fake.start(req, why));
    m.begin_run();
    DrumRunProgress p;
    DrumRunOutcome o;
    CHECK(!fake.poll(p, o));
    m.on_progress(p);
    CHECK_EQ_STR(m.view().progress_label, "Fitting Shape, step 2 of 4");
    CHECK(fake.poll(p, o));
    m.finish(o);
    CHECK(m.state() == DrumState::Matched);
    CHECK(fake.last_request.region_end_s == 20.0 && fake.last_request.source_start_s == 42.1);
    fake.cancel();
    DrumRunOutcome c2;
    CHECK(fake.poll(p, c2) && c2.kind == DrumRunOutcome::Kind::Cancelled);
    return 0;
}

}  // namespace

int main() {
    int rc = 0;
    rc |= test_arguments();
    rc |= test_a_report_with_its_state_ends_the_run();
    rc |= test_a_report_without_the_plugin_state_is_a_failure_not_half_a_result();
    rc |= test_a_state_the_plugin_would_refuse_is_a_failure();
    rc |= test_the_analyzers_own_failure_is_shown();
    rc |= test_exit_130_and_a_crash_and_nothing();
    rc |= test_stop_ends_the_process_and_keeps_nothing();
    rc |= test_an_unreadable_report_is_a_failure_not_a_guess();
    rc |= test_a_missing_analyzer_refuses();
    rc |= test_the_hit_set_is_handed_back_as_a_hit_map();
    rc |= test_a_hit_finder_needs_an_extractor_and_a_readable_region();
    rc |= test_the_model_runs_against_the_fake_runner();
    if (!rc) std::puts("ui_tone_match drum runner: ok");
    return rc;
}
