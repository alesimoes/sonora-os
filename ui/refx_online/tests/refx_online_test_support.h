// SPDX-License-Identifier: GPL-3.0-or-later
//
// Shared by the online reference tests: the CHECK macro, a scratch root of
// their own, and the fake downloader (plugins/analyze/tests/data/
// fake-ytdlp.sh) copied there with its exec bit. No network, no clock: a
// run ends on the child's exit, bounded by a count of polls.
#pragma once

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <random>
#include <string>
#include <thread>

#include "sonora/analyze/refx_online.h"

#define CHECK(c)                                                             \
    do {                                                                     \
        if (!(c)) {                                                          \
            std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            return 1;                                                        \
        }                                                                    \
    } while (0)

namespace sonora::ui_refx_online::test {

namespace fs = std::filesystem;

// Removed with the object; unique per run.
struct ScratchRoot {
    fs::path path;
    ScratchRoot() {
        std::random_device rd;
        path = fs::temp_directory_path() / ("sonora-refx-online-test-" + std::to_string(rd()) + std::to_string(rd()));
        fs::create_directories(path);
    }
    ~ScratchRoot() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

// The fake downloader, executable, at `<root>/bin/yt-dlp`.
inline std::string install_fake(const fs::path& root) {
    const fs::path bin = root / "bin";
    fs::create_directories(bin);
    const fs::path exe = bin / "yt-dlp";
    fs::copy_file(FAKE_YTDLP, exe, fs::copy_options::overwrite_existing);
    fs::permissions(exe, fs::perms::owner_all, fs::perm_options::replace);
    return exe.string();
}

inline void set_mode(const char* mode) { ::setenv("FAKE_YTDLP_MODE", mode, 1); }

// Polls until the run ends; bounded by a count, not by time.
inline analyze::OnlineStatus run_to_end(analyze::OnlineFetcher& f, long max_polls = 5000000) {
    analyze::OnlineStatus s = f.poll();
    for (long i = 0; i < max_polls; ++i) {
        if (s.stage == analyze::OnlineStage::Done || s.stage == analyze::OnlineStage::Failed) return s;
        std::this_thread::yield();
        s = f.poll();
    }
    return s;
}

inline analyze::NormalizedUrl test_url() {
    analyze::NormalizedUrl u;
    analyze::normalize_online_url("https://youtu.be/dQw4w9WgXcQ?t=42&si=x", u);
    return u;
}

}  // namespace sonora::ui_refx_online::test
