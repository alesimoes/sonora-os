// SPDX-License-Identifier: GPL-3.0-or-later
//
// Every use of Claude in Sonora goes through this interface (ADR-0332 §1).
// The one real implementation runs the operator's own, logged-in Claude Code
// CLI (`claude -p`) as a child process; Sonora holds no key and opens no
// socket. Never called from the audio thread: callers run it on their worker.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

#include "sonora/assistant/settings.h"

namespace sonora::assistant {

// Oldest CLI whose flags ADR-0332 §2 relies on; probe() reports older ones
// as NotInstalled ("update Claude Code") rather than letting a flag fail.
constexpr const char* kMinClaudeCodeVersion = "2.1.259";

// Default hard limit for one Mix Assistant request (ADR-0332 §2).
constexpr std::uint32_t kDefaultClaudeTimeLimitMs = 120 * 1000;

// stdout and stderr are each read up to this many bytes; more is BadReply.
constexpr std::size_t kMaxClaudeOutputBytes = 1024 * 1024;

// What probe() found, without spending a token: `claude --version` and
// `claude auth status --json`. probe() can know: installed, version, logged
// in. It cannot always know whether the account's plan includes Claude Code:
// that may only show when a request is refused, so NotEntitled comes from
// probe() when auth status says so, otherwise from a ClaudeResult
// (recognised from the CLI's exit and output, slice L2). Sonora never reads
// the CLI's credential files; it only runs the CLI and reads what it prints.
struct EngineStatus {
    bool installed = false;
    std::string version;  // as printed by the CLI, empty when not installed
    bool logged_in = false;
    // None when usable; otherwise NotInstalled, NotLoggedIn, NotEntitled or
    // EngineError. There is no fallback engine.
    Unavailable reason = Unavailable::NotInstalled;
};

struct ClaudeRequest {
    // The body written to the CLI's stdin, never to argv: it carries track
    // names, which are operator text and may contain anything.
    std::string prompt;
    std::string system_prompt;
    // JSON schema the CLI validates the reply against (--json-schema).
    // Empty: no schema flag.
    std::string json_schema;
    // Our stdio tool server's config (ADR-0331). Empty: no tool server, an
    // empty MCP config, and no tool is allowed at all.
    std::string mcp_config;
    // stream-json gives progress events; json gives one final document.
    bool stream = false;
    int max_turns = 1;
    // Empty: the CLI's default model. Only [A-Za-z0-9._-], never a leading '-'.
    std::string model;
    std::uint32_t time_limit_ms = kDefaultClaudeTimeLimitMs;
    // Our own check of the structured reply after the CLI's schema check
    // (parse_reply for the Mix Assistant). Null accepts any JSON text.
    // A false answer makes the result BadReply.
    std::function<bool(const std::string& json)> accept;
};

struct ClaudeProgress {
    std::string text;           // a short line of what the model is doing
    std::int64_t tokens = -1;   // output tokens so far, -1 when unknown
};

struct ClaudeResult {
    // None on success; TimedOut, Cancelled, BadReply, EngineError,
    // NotEntitled, NotInstalled or NotLoggedIn otherwise.
    Unavailable status = Unavailable::EngineError;
    // The structured reply, already accepted by the CLI's schema and by
    // ClaudeRequest::accept. Empty unless status is None.
    std::string json;
    // For EngineError: the first line of the CLI's stderr, shown as is.
    std::string detail;
};

using ClaudeJobId = std::uint64_t;
constexpr ClaudeJobId kNoClaudeJob = 0;

class ClaudeEngine {
public:
    using ProgressFn = std::function<void(ClaudeJobId, const ClaudeProgress&)>;
    using DoneFn = std::function<void(ClaudeJobId, const ClaudeResult&)>;

    virtual ~ClaudeEngine() = default;

    // Installed? Which version? Logged in? Spends no tokens.
    virtual EngineStatus probe() = 0;

    // Starts one request. `done` is called exactly once per started job, with
    // the final result (including TimedOut and Cancelled); `progress` zero or
    // more times before it. Both may run on the engine's own thread. Returns
    // kNoClaudeJob only if nothing was started, after `done` reported why.
    virtual ClaudeJobId start(const ClaudeRequest& request, ProgressFn progress,
                              DoneFn done) = 0;

    // Stops a job; its `done` reports Cancelled unless it had already ended.
    // Unknown or finished ids are ignored.
    virtual void cancel(ClaudeJobId job) = 0;
};

// "2.1.300" >= "2.1.259"? Numeric per dot-separated field; trailing text
// after a field ("2.1.300 (Claude Code)") is ignored. Unparsable: false.
inline bool claude_version_at_least(const std::string& version, const std::string& minimum) {
    std::size_t a = 0, b = 0;
    auto field = [](const std::string& s, std::size_t& i, long& out) {
        if (i >= s.size() || s[i] < '0' || s[i] > '9') return false;
        out = 0;
        while (i < s.size() && s[i] >= '0' && s[i] <= '9' && out < 1000000)
            out = out * 10 + (s[i++] - '0');
        if (i < s.size() && s[i] == '.') ++i;
        return true;
    };
    for (int n = 0; n < 3; ++n) {
        long x = 0, y = 0;
        if (!field(version, a, x)) return false;
        if (!field(minimum, b, y)) return true;
        if (x != y) return x > y;
    }
    return true;
}

}  // namespace sonora::assistant
