// SPDX-License-Identifier: GPL-3.0-or-later
//
// Finding the user's own downloader (ADR-0350 §3.2 of the plan): SONORA_YTDLP
// when set, else the `online_references.ytdlp_path` preference, else `yt-dlp`
// on PATH. Sonora ships none and installs none. Its `--version` is read by a
// probe that is polled, never waited on, and given up after a count of polls
// (no clock); a version below the minimum is ToolTooOld, which the user
// updates themselves.
#pragma once

#include <memory>
#include <string>

#include "sonora/analyze/refx_online.h"

namespace sonora::platform {
class ChildProcess;
}

namespace sonora::ui_refx_online {

// The oldest release whose flags online_fetch_argv() relies on. A starting
// value; changing it is an ADR-0350 amendment.
inline constexpr const char* kYtdlpMinVersion = "2024.10.07";
// `--version` prints at once; a tool still silent after this many polls is
// stuck and is killed.
inline constexpr int kProbeMaxPolls = 200;

inline constexpr const char* kToolMissingMessage =
    "Online references need yt-dlp, which Sonora does not include. Install it yourself "
    "(for example from your distribution's packages) or set its path in Preferences.";
inline constexpr const char* kToolTooOldMessage =
    "Your yt-dlp is too old for online references. Update it yourself, then try again.";

// The environment the lookup reads, injected so tests do not depend on the
// machine's PATH.
struct ToolLookup {
    std::string env_override;  // SONORA_YTDLP, empty when unset
    std::string pref_path;     // online_references.ytdlp_path
    std::string path_env;      // PATH
};

ToolLookup tool_lookup_from_environment(const analyze::OnlinePrefs& prefs);

// The executable to run, or ToolMissing with `why`. An override that is set
// but not executable is missing too: it never falls through to PATH, so the
// user sees the path they gave.
analyze::OnlineError resolve_ytdlp(const ToolLookup& lookup, std::string& exe, std::string& why);

// "2025.01.01" or "2025.01.01.123456" (a nightly). False when the text is not
// a version.
bool parse_ytdlp_version(const std::string& text, int& year, int& month, int& day);
// Negative when a < b, 0 when equal, positive when a > b; unparsable sorts lowest.
int compare_ytdlp_version(const std::string& a, const std::string& b);

// Runs `<exe> --version` with stdout in `scratch_dir`.
class ToolProbe {
public:
    enum class State { Running, Ok, TooOld, Failed };

    // `max_polls` counts the caller's polls (the panel's timer); a test that
    // polls in a tight loop passes a larger count.
    explicit ToolProbe(int max_polls = kProbeMaxPolls);
    ~ToolProbe();
    bool start(const std::string& exe, const std::string& scratch_dir, std::string& error);
    // Never blocks.
    State poll();
    const std::string& version() const { return version_; }

private:
    State finish();

    std::unique_ptr<platform::ChildProcess> child_;
    std::string out_path_;
    std::string version_;
    int max_polls_;
    int polls_ = 0;
    State state_ = State::Failed;
};

}  // namespace sonora::ui_refx_online
