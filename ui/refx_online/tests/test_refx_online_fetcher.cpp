// SPDX-License-Identifier: GPL-3.0-or-later
//
// The downloader process against the fake (plugins/analyze/tests/data/
// fake-ytdlp.sh): the exact argv, progress and Done, failures typed
// (ToolFailed with a link-free tail, Unavailable for a private video),
// cancel killing the whole group after a count of polls, a chatty stdout
// read in bounded pieces, the size and duration caps, and the root refusal.
// No network and no clock.
#include <dirent.h>

#include <fstream>
#include <vector>

#include "refx_online_test_support.h"
#include "sonora/ui_refx_online/online_cache.h"
#include "sonora/ui_refx_online/process_online_fetcher.h"

using namespace sonora;
using namespace sonora::ui_refx_online;
using namespace sonora::ui_refx_online::test;
using analyze::OnlineError;
using analyze::OnlineStage;

namespace {

struct Env {
    ScratchRoot root;
    std::string exe;
    OnlineCache cache;
    std::string dir;
    Env() : exe(install_fake(root.path)), cache((root.path / "cache").string()) {
        std::string error;
        cache.create(dir, error);
    }
};

std::vector<std::string> read_lines(const fs::path& p) {
    std::ifstream in(p);
    std::vector<std::string> out;
    for (std::string line; std::getline(in, line);) out.push_back(line);
    return out;
}

// Live (non-zombie) processes in group `pgid`, from /proc.
int group_members(long long pgid) {
    DIR* d = ::opendir("/proc");
    if (!d) return 0;
    int alive = 0;
    while (dirent* e = ::readdir(d)) {
        if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
        std::ifstream st(std::string("/proc/") + e->d_name + "/stat");
        std::string text;
        std::getline(st, text);
        const std::size_t paren = text.rfind(')');
        if (paren == std::string::npos) continue;
        char state = 0;
        long long ppid = 0, pgrp = 0;
        if (std::sscanf(text.c_str() + paren + 1, " %c %lld %lld", &state, &ppid, &pgrp) == 3 && pgrp == pgid &&
            state != 'Z')
            ++alive;
    }
    ::closedir(d);
    return alive;
}

bool group_alive(long long pgid) { return group_members(pgid) > 0; }

int test_parsers() {
    int pct = -1;
    CHECK(parse_download_percent("[download]  42.5% of 3.00MiB at 1.00MiB/s", pct) && pct == 42);
    CHECK(parse_download_percent("[download] 100.0% of 1.00MiB", pct) && pct == 100);
    CHECK(!parse_download_percent("[download] Destination: ref.webm", pct));
    CHECK(!parse_download_percent("[download] 140.0% of", pct));
    CHECK(!parse_download_percent("[youtube] 10% of", pct));
    CHECK(is_convert_line("[ExtractAudio] Destination: ref.wav"));
    CHECK(scrub_links("ERROR: https://www.youtube.com/watch?v=x failed") == "ERROR: <link> failed");
    CHECK(scrub_links("see http://a.b/c\nand https://d") == "see <link>\nand <link>");
    CHECK(scrub_links("httpd is fine") == "httpd is fine");
    return 0;
}

int test_exact_argv() {
    Env env;
    const fs::path argv_file = env.root.path / "argv.txt";
    set_mode("argv-echo");
    ::setenv("FAKE_YTDLP_ARGV_FILE", argv_file.c_str(), 1);
    ProcessOnlineFetcher f(env.exe);
    CHECK(f.start(test_url(), env.dir) == OnlineError::None);
    run_to_end(f);
    std::vector<std::string> got = read_lines(argv_file);
    std::vector<std::string> want = analyze::online_fetch_argv(env.exe, env.dir, test_url());
    want.erase(want.begin());  // the fake sees its own argv[0] apart
    CHECK(got == want);
    CHECK(got.size() >= 2 && got[got.size() - 2] == "--" && got.back() == "https://www.youtube.com/watch?v=dQw4w9WgXcQ");
    bool no_playlist = false, ignore_config = false;
    for (const std::string& a : got) {
        no_playlist |= a == "--no-playlist";
        ignore_config |= a == "--ignore-config";
        CHECK(a.find("cookie") == std::string::npos && a.find("user-agent") == std::string::npos);
        CHECK(a != "--exec" && a != "--referer" && a != "--add-header");
    }
    CHECK(no_playlist && ignore_config);
    ::unsetenv("FAKE_YTDLP_ARGV_FILE");
    return 0;
}

int test_ok_done() {
    Env env;
    set_mode("ok");
    ProcessOnlineFetcher f(env.exe);
    CHECK(f.start(test_url(), env.dir) == OnlineError::None);
    const analyze::OnlineStatus s = run_to_end(f);
    CHECK(s.stage == OnlineStage::Done && s.error == OnlineError::None && s.percent == 100);
    CHECK(s.output_file == (fs::path(env.dir) / "ref.wav").string());
    double seconds = -1.0;
    CHECK(wav_duration_s(s.output_file, seconds) && seconds > 0.0 && seconds < 0.01);
    CHECK(env.cache.release(env.dir, false) && !fs::exists(env.dir));
    return 0;
}

int test_failures_typed() {
    {
        Env env;
        set_mode("fail");
        ProcessOnlineFetcher f(env.exe);
        CHECK(f.start(test_url(), env.dir) == OnlineError::None);
        const analyze::OnlineStatus s = run_to_end(f);
        CHECK(s.stage == OnlineStage::Failed && s.error == OnlineError::ToolFailed && s.exit_code == 1);
        CHECK(s.stderr_tail.find("unable to download") != std::string::npos);
        CHECK(s.stderr_tail.size() <= analyze::kOnlineStderrTailBytes);
    }
    {
        Env env;
        set_mode("private");
        ProcessOnlineFetcher f(env.exe);
        CHECK(f.start(test_url(), env.dir) == OnlineError::None);
        const analyze::OnlineStatus s = run_to_end(f);
        CHECK(s.stage == OnlineStage::Failed && s.error == OnlineError::Unavailable);
    }
    return 0;
}

int test_cancel_kills_group() {
    Env env;
    set_mode("hang");
    FetcherOptions o;
    o.kill_after_polls = 3;
    ProcessOnlineFetcher f(env.exe, o);
    CHECK(f.start(test_url(), env.dir) == OnlineError::None);
    const long long pgid = f.group_id();
    CHECK(pgid > 0);
    // Let the fake set its trap and fork its child (two members at least):
    // waited on by state, bounded by a count.
    for (long i = 0; i < 200000 && group_members(pgid) < 2; ++i) std::this_thread::yield();
    CHECK(group_members(pgid) >= 2);
    f.cancel();
    CHECK(f.poll().stage == OnlineStage::Downloading);  // SIGTERM only: the fake ignores it
    CHECK(group_alive(pgid));
    const analyze::OnlineStatus s = run_to_end(f, 10);
    CHECK(s.stage == OnlineStage::Failed && s.error == OnlineError::Cancelled);
    bool gone = false;
    for (long i = 0; i < 200000 && !gone; ++i) {
        gone = !group_alive(pgid);
        if (!gone) std::this_thread::yield();
    }
    CHECK(gone);  // the forked child died with the leader
    CHECK(env.cache.release(env.dir, false) && !fs::exists(env.dir));
    return 0;
}

int test_spam_bounded() {
    Env env;
    set_mode("spam");
    ProcessOnlineFetcher f(env.exe);
    CHECK(f.start(test_url(), env.dir) == OnlineError::None);
    const analyze::OnlineStatus s = run_to_end(f);
    // It wrote no audio: a typed failure, and the log never counted as the download.
    CHECK(s.stage == OnlineStage::Failed && s.error == OnlineError::ToolFailed);
    CHECK(s.stderr_tail.size() <= analyze::kOnlineStderrTailBytes);
    return 0;
}

int test_caps() {
    {
        Env env;
        set_mode("ok");
        FetcherOptions o;
        o.max_duration_s = 1e-6;
        ProcessOnlineFetcher f(env.exe, o);
        CHECK(f.start(test_url(), env.dir) == OnlineError::None);
        const analyze::OnlineStatus s = run_to_end(f);
        CHECK(s.error == OnlineError::ToolFailed && s.stderr_tail == kTooLongRefusal);
    }
    {
        Env env;
        set_mode("ok");
        FetcherOptions o;
        o.max_bytes = 10;
        ProcessOnlineFetcher f(env.exe, o);
        CHECK(f.start(test_url(), env.dir) == OnlineError::None);
        const analyze::OnlineStatus s = run_to_end(f);
        CHECK(s.error == OnlineError::ToolFailed && s.stderr_tail == kTooLargeRefusal);
    }
    return 0;
}

int test_root_refused() {
    Env env;
    const fs::path argv_file = env.root.path / "argv.txt";
    set_mode("argv-echo");
    ::setenv("FAKE_YTDLP_ARGV_FILE", argv_file.c_str(), 1);
    FetcherOptions o;
    o.is_root = [] { return true; };
    ProcessOnlineFetcher f(env.exe, o);
    CHECK(f.start(test_url(), env.dir) == OnlineError::ToolFailed);
    CHECK(f.group_id() == 0);
    const analyze::OnlineStatus s = f.poll();
    CHECK(s.stage == OnlineStage::Failed && s.stderr_tail == kRootRefusal);
    CHECK(!fs::exists(argv_file));  // no process ran
    ::unsetenv("FAKE_YTDLP_ARGV_FILE");
    return 0;
}

int test_gate_off_spawns_nothing() {
    Env env;
    const fs::path argv_file = env.root.path / "argv.txt";
    set_mode("argv-echo");
    ::setenv("FAKE_YTDLP_ARGV_FILE", argv_file.c_str(), 1);
    ProcessOnlineFetcherFactory factory(env.exe);
    analyze::OnlinePrefs prefs;  // off by default
    analyze::OnlineFetcher* f = nullptr;
    CHECK(analyze::open_online_fetch(prefs, "https://youtu.be/dQw4w9WgXcQ", env.dir, factory, f) ==
          OnlineError::Disabled);
    CHECK(f == nullptr && !fs::exists(argv_file));
    ::unsetenv("FAKE_YTDLP_ARGV_FILE");
    return 0;
}

}  // namespace

int main() {
    if (int r = test_parsers()) return r;
    if (int r = test_exact_argv()) return r;
    if (int r = test_ok_done()) return r;
    if (int r = test_failures_typed()) return r;
    if (int r = test_cancel_kills_group()) return r;
    if (int r = test_spam_bounded()) return r;
    if (int r = test_caps()) return r;
    if (int r = test_root_refused()) return r;
    if (int r = test_gate_off_spawns_nothing()) return r;
    std::puts("refx online fetcher: ok");
    return 0;
}
