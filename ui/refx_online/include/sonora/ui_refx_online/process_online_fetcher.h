// SPDX-License-Identifier: GPL-3.0-or-later
//
// The downloader process (ADR-0350, plan §3.2), the edge behind
// analyze::OnlineFetcher, in the UI process like ToneMatchRunner: never in
// the engine, never in sonora-analyze, which stay without network. The
// argument vector is analyze::online_fetch_argv() and nothing else, spawned
// without a shell, in a process group of its own. Progress is read from the
// tail of its stdout (a bounded read: a chatty tool cannot grow memory).
// Cancel sends SIGTERM to the group, then SIGKILL after a count of polls:
// no clock. A download over the size cap is stopped while it runs; one over
// the duration cap is refused when it ends. It refuses to run as root.
//
// The caller owns `out_dir` (OnlineCache) and deletes it after any ending.
#pragma once

#include <functional>
#include <memory>
#include <string>

#include "sonora/analyze/refx_online.h"

namespace sonora::platform {
class ChildProcess;
}

namespace sonora::ui_refx_online {

// Plan Q8: a song, not an album or a stream; enough to keep the disk safe.
inline constexpr double kOnlineMaxDurationS = 20.0 * 60.0;
inline constexpr long long kOnlineMaxBytes = 200LL * 1024 * 1024;
// Polls between SIGTERM and SIGKILL (at the panel's 100 ms timer, 2 s).
inline constexpr int kOnlineKillAfterPolls = 20;
// The most of the stdout tail read per poll.
inline constexpr std::size_t kOnlineProgressTailBytes = 4096;

inline constexpr const char* kRootRefusal = "online references never run the downloader as root";
inline constexpr const char* kTooLongRefusal = "the video is longer than 20 minutes";
inline constexpr const char* kTooLargeRefusal = "the download is larger than 200 MB";

struct FetcherOptions {
    int kill_after_polls = kOnlineKillAfterPolls;
    long long max_bytes = kOnlineMaxBytes;
    double max_duration_s = kOnlineMaxDurationS;
    // Injected so a test can play root; the default asks the OS.
    std::function<bool()> is_root;
};

// One line of the downloader's stdout: "[download]  42.5% of ..." gives the
// percent, "[ExtractAudio] ..." says the conversion began. Anything else is
// ignored.
bool parse_download_percent(const std::string& line, int& percent);
bool is_convert_line(const std::string& line);

// The duration of a PCM WAV from its header; false when it is not one.
bool wav_duration_s(const std::string& path, double& seconds);

// Removes every `https://...` run from a stderr tail, so a ToolFailed
// message never carries a link.
std::string scrub_links(std::string text);

class ProcessOnlineFetcher final : public analyze::OnlineFetcher {
public:
    ProcessOnlineFetcher(std::string exe, FetcherOptions options = {});
    ~ProcessOnlineFetcher() override;

    analyze::OnlineError start(const analyze::NormalizedUrl& url, const std::string& out_dir) override;
    analyze::OnlineStatus poll() override;
    void cancel() override;

    // The group's id while it runs, 0 after: for the tests that prove the
    // whole group ended.
    long long group_id() const;

private:
    void read_progress();
    void check_size();
    void finish_cancel();
    void finish_exit();
    void fail(analyze::OnlineError e, const std::string& message);

    std::string exe_;
    FetcherOptions options_;
    std::string out_dir_, stdout_path_, stderr_path_;
    std::unique_ptr<platform::ChildProcess> child_;
    analyze::OnlineStatus status_;
    analyze::OnlineError cancel_reason_ = analyze::OnlineError::None;
    std::string cancel_message_;
    int cancel_polls_ = -1;  // -1: not cancelling
};

// The production factory for analyze::open_online_fetch().
class ProcessOnlineFetcherFactory final : public analyze::OnlineFetcherFactory {
public:
    explicit ProcessOnlineFetcherFactory(std::string exe, FetcherOptions options = {});
    analyze::OnlineFetcher* create() override;

private:
    std::string exe_;
    FetcherOptions options_;
    std::unique_ptr<ProcessOnlineFetcher> fetcher_;
};

}  // namespace sonora::ui_refx_online
