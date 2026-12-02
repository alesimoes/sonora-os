// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Sync Tracks runner (ADR-0353) over a scripted analyzer: the argv it
// passes, progress read from stderr, a report parsed on exit 0, a failure's
// message on exit 1, and cancel. The script stands in for sonora-analyze, so
// no audio is analysed here. Progress is polled until the child ends, with
// no clock involved.
#include <cstdio>
#include <cstdlib>
#include <unistd.h>
#include <filesystem>
#include <fstream>
#include <string>

#include "sonora/ui_sync_tracks/sync_feel.h"
#include "sonora/ui_sync_tracks/sync_job.h"

using namespace sonora::ui_sync_tracks;
namespace fs = std::filesystem;

namespace {

int g_failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                                                 \
        }                                                                                 \
    } while (0)

const char* kReport =
    R"({"pass":"sync-tracks","schema":1,"sample_rate":48000,"frames":480000,"reference_mode":"auto",)"
    R"("tempo_found":true,"bpm":120,"bpm_confidence":0.8,"session_bpm":120,"key":"A minor","key_confidence":0.6,)"
    R"("beats":[24000,48000],"units":[{"name":"Bass","track_ids":[3],"reference":false,"applied":true,"reason":"",)"
    R"("confidence":0.9,"onsets":40,"segments":[{"start":0,"offset":240,"confidence":0.9,"matches":20}],"joins":[]}]})";

std::string script(const std::string& dir, const std::string& name, const std::string& body) {
    const std::string path = (fs::path(dir) / name).string();
    std::ofstream f(path);
    f << "#!/bin/sh\n" << body;
    f.close();
    fs::permissions(path, fs::perms::owner_all);
    return path;
}

std::string report_file(const std::string& dir) {
    const std::string path = (fs::path(dir) / "report.json").string();
    std::ofstream(path) << kReport;
    return path;
}

SyncJobOutcome run_to_end(SyncJobRunner& r, SyncJobProgress& last) {
    SyncJobOutcome out;
    while (!r.poll(last, out)) {
    }
    return out;
}

void test_feel_presets() {
    SyncFeel f;
    CHECK(sync_feel_name(f) == "natural");
    CHECK(sync_feel_caption(f) == "Natural: corrects only notes off by more than 5 ms and removes 100 % of the error.");
    CHECK(sync_feel_preset("tight", f) && f.tolerance_ms == 1.5 && f.strength == 1.0 && sync_feel_name(f) == "tight");
    CHECK(sync_feel_preset("loose", f) && f.tolerance_ms == 10.0 && f.strength == 0.5);
    CHECK(!sync_feel_preset("custom", f));
    f.strength = 0.65;
    CHECK(sync_feel_name(f) == "custom");
    f.scan_ms = 30.0;
    CHECK(sync_feel_preset("natural", f) && f.strength == 1.0 && f.scan_ms == 30.0);  // presets keep the scan
    const SyncFeel c = sync_feel_clamped({40.0, -1.0, 5.0, 200.0});
    CHECK(c.tolerance_ms == 30.0 && c.strength == 0.0 && c.scan_ms == 20.0 && c.max_lag_ms == 120.0);
}

void test_args_and_progress() {
    SyncJobRequest q;
    q.session_path = "/s";
    q.reference = "grid";
    q.tracks = {3, 7};
    const auto a = sync_job_args(q, "/r.json");
    // Natural is what a fresh request carries (owner, 2026-12-01).
    CHECK(a.size() == 17 && a[0] == "sync-tracks" && a[4] == "grid" && a[6] == "3,7");
    CHECK(a[7] == "--tolerance" && a[8] == "5.0" && a[9] == "--strength" && a[10] == "1.00");
    CHECK(a[11] == "--scan" && a[12] == "80" && a[13] == "--max-lag" && a[14] == "120");
    CHECK(a[15] == "--out" && a[16] == "/r.json");
    q.tolerance_ms = 1.5;
    q.strength = 0.5;
    q.scan_ms = 30.0;
    q.keep_feel = {7};
    const auto t = sync_job_args(q, "/r.json");
    CHECK(t.size() == 19 && t[8] == "1.5" && t[10] == "0.50" && t[12] == "30" && t[15] == "--keep-feel" && t[16] == "7");
    CHECK(sync_decimal(0.5, 2) == "0.50" && sync_decimal(10, 1) == "10.0");
    int s = 0, n = 0;
    CHECK(parse_sync_progress("sync-tracks: step 3 of 8", s, n) && s == 3 && n == 8);
    CHECK(!parse_sync_progress("sync-tracks: step 9 of 8", s, n));
    CHECK(!parse_sync_progress("something else", s, n));
}

void test_done_and_failed(const std::string& dir) {
    // The script copies the prepared report to the path after --out.
    const std::string src = report_file(dir);
    const std::string ok = script(dir, "ok.sh",
                                  "for a; do last=$out; out=$a; done\n"
                                  "echo 'sync-tracks: step 2 of 2' >&2\n"
                                  "cp '" + src + "' \"$out\"\n");
    std::string why;
    auto r = make_sync_process_runner(ok, why);
    CHECK(r != nullptr);
    if (!r) return;
    SyncJobRequest q;
    q.session_path = dir;
    CHECK(r->start(q, why));
    SyncJobProgress p;
    const auto out = run_to_end(*r, p);
    CHECK(out.kind == SyncJobOutcome::Kind::Done);
    CHECK(out.report.units.size() == 1 && out.report.key == "A minor");
    CHECK(p.known && p.step == 2 && p.steps == 2);

    const std::string bad = script(dir, "bad.sh", "echo 'sonora-analyze: sync-tracks: no track has a beat to follow' >&2\nexit 1\n");
    auto rb = make_sync_process_runner(bad, why);
    CHECK(rb && rb->start(q, why));
    if (!rb) return;
    const auto f = run_to_end(*rb, p);
    CHECK(f.kind == SyncJobOutcome::Kind::Failed && f.message.find("no track has a beat") != std::string::npos);

    // Regression: the drum scan's progress line came last and was shown as the error.
    const std::string drums = script(dir, "drums.sh",
                                     "echo 'sync-tracks: drums 0 of 35' >&2\n"
                                     "echo 'sonora-analyze: sync report: the proposed tempo map does not start at frame 0' >&2\n"
                                     "echo 'sync-tracks: drums 1 of 35' >&2\nexit 1\n");
    auto rd = make_sync_process_runner(drums, why);
    CHECK(rd && rd->start(q, why));
    if (!rd) return;
    SyncJobProgress pd;
    const auto fd = run_to_end(*rd, pd);
    CHECK(fd.kind == SyncJobOutcome::Kind::Failed);
    CHECK(fd.message == "sync report: the proposed tempo map does not start at frame 0");
    CHECK(pd.known && pd.drums && pd.step == 1 && pd.steps == 35);
    int a = 0, b = 0;
    CHECK(parse_sync_progress("sync-tracks: drums 3 of 35", a, b) && a == 3 && b == 35);
}

void test_cancel(const std::string& dir) {
    // Waits on a fifo nobody writes, so only the cancel ends it.
    const std::string fifo = (fs::path(dir) / "never").string();
    CHECK(std::system(("mkfifo '" + fifo + "'").c_str()) == 0);
    const std::string hang = script(dir, "hang.sh", "read x < '" + fifo + "'\n");
    std::string why;
    auto r = make_sync_process_runner(hang, why);
    CHECK(r != nullptr);
    if (!r) return;
    SyncJobRequest q;
    q.session_path = dir;
    CHECK(r->start(q, why));
    r->cancel();
    SyncJobProgress p;
    CHECK(run_to_end(*r, p).kind == SyncJobOutcome::Kind::Cancelled);
}

}  // namespace

int main() {
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path(ec) / ("sonora-sync-job-test-" + std::to_string(::getpid()));
    fs::create_directories(dir, ec);
    test_feel_presets();
    test_args_and_progress();
    test_done_and_failed(dir.string());
    test_cancel(dir.string());
    fs::remove_all(dir, ec);
    if (g_failures) std::fprintf(stderr, "%d check(s) failed\n", g_failures);
    return g_failures ? 1 : 0;
}
