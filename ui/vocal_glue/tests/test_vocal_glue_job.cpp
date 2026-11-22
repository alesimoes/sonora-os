// SPDX-License-Identifier: GPL-3.0-or-later
//
// Running the analyzer as a separate process: the argument lists, the
// progress and key-report parsers, and every way a job ends (report, cancel,
// the analyzer's own failure, a crash before a report). The analyzer is a
// small shell script that plays each ending, so no real analysis runs here.
#include <sys/stat.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>

#include "vocal_glue_test_support.h"

using namespace sonora::ui_vocal_glue;
using namespace sonora::ui_vocal_glue::test;
namespace analyze = sonora::analyze;
namespace fs = std::filesystem;

namespace {

struct Dir {
    fs::path path;
    Dir() {
        std::error_code ec;
        path = fs::temp_directory_path(ec) / ("sonora-vg-test-" + std::to_string(::getpid()));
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
    std::string read(const char* name) const {
        std::ifstream in(path / name);
        std::stringstream ss;
        ss << in.rdbuf();
        return ss.str();
    }
};

// Polls until the job ends; the bound is progress (a count of polls), never
// a clock, and the process ends by itself.
bool finish(VocalGlueRunner& r, JobProgress& p, JobOutcome& o) {
    for (int i = 0; i < 50'000'000; ++i) {
        if (r.poll(p, o)) return true;
        std::this_thread::yield();
    }
    return false;
}

JobRequest harmony_request() {
    JobRequest r;
    r.kind = JobRequest::Kind::Harmony;
    r.vocal_path = "/s/Audio Files/Lead Vox.wav";
    r.mix_path = "/s/mix.wav";
    r.out_dir = "/jobs/1";
    r.spec.key.tonic = 2;
    r.spec.key.confidence = 0.8;
    r.spec.voices = analyze::harmony_preset(analyze::HarmonyPreset::ThirdAboveSixthBelow);
    return r;
}

int test_arguments() {
    const JobRequest h = harmony_request();
    const std::vector<std::string> want_h = {"vocalglue", "harmony", "--vocal", "/s/Audio Files/Lead Vox.wav", "--mix",
                                             "/s/mix.wav", "--spec", "/tmp/spec.json", "--out-dir", "/jobs/1", "--out",
                                             "/tmp/r.json"};
    CHECK(job_args(h, "/tmp/spec.json", "/tmp/r.json") == want_h);  // paths go through untouched
    JobRequest k = h;
    k.kind = JobRequest::Kind::DetectKey;
    const std::vector<std::string> want_k = {"vocalglue", "harmony", "--vocal", "/s/Audio Files/Lead Vox.wav", "--mix",
                                             "/s/mix.wav", "--detect-key", "--out", "/tmp/r.json"};
    CHECK(job_args(k, "", "/tmp/r.json") == want_k);
    JobRequest s;
    s.kind = JobRequest::Kind::Seat;
    s.session_path = "/sessions/one";
    s.track_id = "7";
    CHECK((job_args(s, "", "/tmp/r.json") ==
           std::vector<std::string>{"vocalglue", "seat", "--session", "/sessions/one", "--track", "7", "--out", "/tmp/r.json"}));
    s.reference_path = "/refs/my reference.wav";
    s.region_start_s = 5.0;
    s.region_end_s = 25.5;
    s.isolate = true;
    const auto a = job_args(s, "", "/tmp/r.json");
    CHECK((a == std::vector<std::string>{"vocalglue", "seat", "--session", "/sessions/one", "--track", "7", "--ref",
                                         "/refs/my reference.wav", "--region", "5.000:25.500", "--isolate", "hpss",
                                         "--out", "/tmp/r.json"}));
    return 0;
}

int test_progress_lines() {
    double f = 0;
    int e = 0, b = 0;
    CHECK(parse_harmony_progress("vocalglue: harmony 40%", f) && f > 0.39 && f < 0.41);
    CHECK(!parse_harmony_progress("vocalglue: harmony 140%", f));
    CHECK(!parse_harmony_progress("vocalglue: key D major, confidence 0.82", f));
    CHECK(parse_seat_progress("vocalglue: evaluation 132 of 300", e, b) && e == 132 && b == 300);
    CHECK(!parse_seat_progress("evaluation 500 of 300", e, b));
    CHECK(!parse_seat_progress("loading the session", e, b));
    return 0;
}

int test_key_report_is_strict() {
    KeyDetection k;
    std::string err;
    CHECK(parse_key_report(R"({"pass":"vocalglue.key","schema":1,"key":{"tonic":2,"mode":"major","confidence":0.82},"needs_confirmation":false})", k, err));
    CHECK(k.key.tonic == 2 && k.key.mode == analyze::ScaleMode::Major && !k.needs_confirmation);
    CHECK(parse_key_report(R"({"pass":"vocalglue.key","schema":1,"key":{"tonic":9,"mode":"minor","confidence":0.3},"needs_confirmation":true})", k, err));
    CHECK(k.needs_confirmation && k.key.mode == analyze::ScaleMode::Minor);
    CHECK(!parse_key_report(R"({"pass":"vocalglue.seat","schema":1,"key":{"tonic":2,"mode":"major","confidence":0.8},"needs_confirmation":false})", k, err));
    CHECK(!parse_key_report(R"({"pass":"vocalglue.key","schema":1,"key":{"tonic":2,"mode":"major","confidence":0.8}})", k, err));
    CHECK(!parse_key_report("not json", k, err));
    return 0;
}

int test_the_preview_name_follows_the_analyzers() {
    CHECK_EQ_STR(harmony_stem("/s/Audio Files/Lead Vox.wav"), "Lead_Vox");
    CHECK_EQ_STR(harmony_preview_name("/s/lead-1.wav"), "lead-1_harmony_preview.wav");
    return 0;
}

int test_a_harmony_report_ends_the_job_and_the_spec_is_written() {
    Dir d;
    const JobRequest req = harmony_request();
    std::string json, err;
    CHECK(analyze::harmony_report_to_json(harmony_report(req.spec), json, err));
    const std::string fixture = d.file("report.json", json);
    const std::string spec_copy = (d.path / "spec-seen.json").string();
    const std::string exe = d.script(
        "ok.sh", "echo 'vocalglue: harmony 40%' >&2\nprev=\nfor a in \"$@\"; do if [ \"$prev\" = --spec ]; then cp \"$a\" '" +
                     spec_copy + "'; fi; prev=\"$a\"; done\ncp '" + fixture + "' \"$out\"");
    std::string why;
    auto runner = make_process_runner(exe, why);
    CHECK(runner != nullptr);
    CHECK(runner->start(req, why));
    JobProgress p;
    JobOutcome o;
    CHECK(finish(*runner, p, o));
    CHECK(o.kind == JobOutcome::Kind::Done);
    CHECK(o.harmony.files.size() == 2 && o.harmony.spec.voices[1].degree_offset == -5);
    CHECK(p.known && p.fraction > 0.39 && p.fraction < 0.41);
    analyze::HarmonySpec seen;
    CHECK(analyze::parse_harmony_spec_text(d.read("spec-seen.json"), seen, err));
    CHECK(seen.voices.size() == 2 && seen.key.tonic == 2 && !seen.key_confirmed);
    return 0;
}

int test_a_key_report_ends_a_detection() {
    Dir d;
    const std::string fixture = d.file(
        "key.json", R"({"pass":"vocalglue.key","schema":1,"key":{"tonic":2,"mode":"major","confidence":0.41},"needs_confirmation":true})");
    std::string why;
    auto runner = make_process_runner(d.script("key.sh", "cp '" + fixture + "' \"$out\""), why);
    CHECK(runner);
    JobRequest r = harmony_request();
    r.kind = JobRequest::Kind::DetectKey;
    CHECK(runner->start(r, why));
    JobProgress p;
    JobOutcome o;
    CHECK(finish(*runner, p, o));
    CHECK(o.kind == JobOutcome::Kind::Done && o.key.needs_confirmation && o.key.key.confidence < 0.5);
    return 0;
}

int test_a_seat_report_with_progress() {
    Dir d;
    std::string json, err;
    CHECK(analyze::seat_report_to_json(seat_report(), json, err));
    const std::string fixture = d.file("seat.json", json);
    std::string why;
    auto runner = make_process_runner(
        d.script("seat.sh", "echo 'vocalglue: evaluation 3 of 10' >&2\ncp '" + fixture + "' \"$out\""), why);
    CHECK(runner);
    JobRequest r;
    r.kind = JobRequest::Kind::Seat;
    r.session_path = "/sessions/one";
    r.track_id = "7";
    CHECK(runner->start(r, why));
    JobProgress p;
    JobOutcome o;
    CHECK(finish(*runner, p, o));
    CHECK(o.kind == JobOutcome::Kind::Done && o.seat.proposal.bed_cuts.size() == 2);
    CHECK(p.known && p.evaluation == 3 && p.budget == 10);
    return 0;
}

int test_failure_cancel_and_crash() {
    Dir d;
    std::string why;
    JobProgress p;
    JobOutcome o;
    {
        auto r = make_process_runner(d.script("fail.sh", "echo 'sonora-analyze: harmony: key confidence below 0.5' >&2\nexit 1"), why);
        CHECK(r && r->start(harmony_request(), why) && finish(*r, p, o));
        CHECK(o.kind == JobOutcome::Kind::Failed);
        CHECK_EQ_STR(o.message, "sonora-analyze: harmony: key confidence below 0.5");
    }
    {
        auto r = make_process_runner(d.script("c130.sh", "exit 130"), why);
        CHECK(r && r->start(harmony_request(), why) && finish(*r, p, o));
        CHECK(o.kind == JobOutcome::Kind::Cancelled);
    }
    {
        auto r = make_process_runner(d.script("crash.sh", "kill -9 $$"), why);
        CHECK(r && r->start(harmony_request(), why) && finish(*r, p, o));
        CHECK(o.kind == JobOutcome::Kind::Interrupted);
    }
    {
        auto r = make_process_runner(d.script("empty.sh", "exit 0"), why);  // success with no report
        CHECK(r && r->start(harmony_request(), why) && finish(*r, p, o));
        CHECK(o.kind == JobOutcome::Kind::Interrupted);
    }
    {
        auto r = make_process_runner(d.script("junk.sh", "echo '{}' > \"$out\""), why);
        CHECK(r && r->start(harmony_request(), why) && finish(*r, p, o));
        CHECK(o.kind == JobOutcome::Kind::Failed && !o.message.empty());
    }
    return 0;
}

int test_a_missing_analyzer_is_refused() {
    std::string why;
    CHECK(make_process_runner("/no/such/sonora-analyze", why) == nullptr);
    CHECK(why.find("sonora-analyze") != std::string::npos);
    return 0;
}

int test_the_fake_plays_its_script() {
    FakeVocalGlueRunner f;
    JobProgress step;
    step.known = true;
    step.fraction = 0.5;
    f.steps.push_back(step);
    f.outcome.kind = JobOutcome::Kind::Done;
    std::string err;
    CHECK(f.start(harmony_request(), err));
    JobProgress p;
    JobOutcome o;
    CHECK(!f.poll(p, o) && p.fraction == 0.5);
    f.cancel();
    CHECK(f.poll(p, o) && o.kind == JobOutcome::Kind::Cancelled);
    return 0;
}

}  // namespace

int main() {
    int rc = 0;
    rc |= test_arguments();
    rc |= test_progress_lines();
    rc |= test_key_report_is_strict();
    rc |= test_the_preview_name_follows_the_analyzers();
    rc |= test_a_harmony_report_ends_the_job_and_the_spec_is_written();
    rc |= test_a_key_report_ends_a_detection();
    rc |= test_a_seat_report_with_progress();
    rc |= test_failure_cancel_and_crash();
    rc |= test_a_missing_analyzer_is_refused();
    rc |= test_the_fake_plays_its_script();
    return rc;
}
