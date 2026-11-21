// SPDX-License-Identifier: GPL-3.0-or-later
//
// The restricted `claude -p` command line as data (ADR-0332 §2), so a test
// can pin every flag. Pure: no PATH lookup, no getenv, no spawn. The
// inherited environment comes in as a list and goes out filtered.
#pragma once

#include <string>
#include <vector>

#include "sonora/assistant/claude_engine.h"
#include "sonora/assistant/process_launcher.h"

namespace sonora::assistant {

constexpr const char* kClaudeExecutable = "claude";
constexpr const char* kEmptyMcpConfig = "{\"mcpServers\":{}}";
constexpr const char* kSonoraToolPattern = "mcp__sonora__*";

namespace detail {

inline bool starts_with(const std::string& s, const char* prefix) {
    return s.compare(0, std::char_traits<char>::length(prefix), prefix) == 0;
}

// Credentials or backend switches that would bypass the operator's login,
// and the history switch we set ourselves. CLAUDE_CONFIG_DIR is kept: the
// login lives under it, and we never set it.
inline bool dropped_env(const std::string& entry) {
    static const char* const exact[] = {"ANTHROPIC_API_KEY=", "ANTHROPIC_AUTH_TOKEN=",
                                        "ANTHROPIC_PROFILE=",
                                        "CLAUDE_CODE_SKIP_PROMPT_HISTORY="};
    for (const char* e : exact)
        if (starts_with(entry, e)) return true;
    return starts_with(entry, "CLAUDE_CODE_USE_") || entry.find('=') == std::string::npos;
}

inline bool safe_model_name(const std::string& m) {
    if (m.empty() || m[0] == '-') return false;
    for (char c : m) {
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        if (!ok) return false;
    }
    return true;
}

}  // namespace detail

// The child's environment: `inherited` ("NAME=value") minus the entries
// above, plus CLAUDE_CODE_SKIP_PROMPT_HISTORY=1.
inline std::vector<std::string> build_claude_env(const std::vector<std::string>& inherited) {
    std::vector<std::string> env;
    env.reserve(inherited.size() + 1);
    for (const std::string& e : inherited)
        if (!detail::dropped_env(e)) env.push_back(e);
    env.push_back("CLAUDE_CODE_SKIP_PROMPT_HISTORY=1");
    return env;
}

// The argv for one request. Never --bare (it needs an API key), never a
// --dangerously-* flag, and never the prompt: that goes to stdin. False,
// with `error`, for a request that cannot be expressed safely.
inline bool build_claude_argv(const ClaudeRequest& r, std::vector<std::string>& argv,
                              std::string& error) {
    argv.clear();
    if (!r.model.empty() && !detail::safe_model_name(r.model)) {
        error = "model name refused";
        return false;
    }
    if (r.max_turns < 1) {
        error = "max_turns must be at least 1";
        return false;
    }
    const bool tools = !r.mcp_config.empty();
    argv = {kClaudeExecutable, "-p", "--restricted", "--tools", "",
            "--strict-mcp-config", "--mcp-config", tools ? r.mcp_config : kEmptyMcpConfig};
    if (tools) argv.insert(argv.end(), {"--allowedTools", kSonoraToolPattern});
    argv.insert(argv.end(), {"--permission-mode", "dontAsk", "--permission-prompts", "none",
                             "--disable-slash-commands", "--no-session-persistence",
                             "--output-format", r.stream ? "stream-json" : "json"});
    if (r.stream) argv.push_back("--verbose");
    if (!r.json_schema.empty()) argv.insert(argv.end(), {"--json-schema", r.json_schema});
    argv.insert(argv.end(), {"--max-turns", std::to_string(r.max_turns), "--system-prompt",
                             r.system_prompt});
    if (!r.model.empty()) argv.insert(argv.end(), {"--model", r.model});
    return true;
}

// Everything the launcher needs for one request.
inline bool build_claude_process(const ClaudeRequest& r, const std::vector<std::string>& inherited,
                                 ProcessSpec& spec, std::string& error) {
    if (!build_claude_argv(r, spec.argv, error)) return false;
    spec.env = build_claude_env(inherited);
    spec.stdin_body = r.prompt;
    spec.fresh_temp_cwd = true;
    spec.max_output_bytes = kMaxClaudeOutputBytes;
    spec.time_limit_ms = r.time_limit_ms;
    return true;
}

// How a finished child maps onto the operator's states, before its stdout is
// parsed. None means "exited 0 within the caps": the reply still has to pass
// the schema and ClaudeRequest::accept.
inline Unavailable claude_status_from_outcome(const ProcessOutcome& o) {
    switch (o.end) {
    case ProcessEnd::NotFound: return Unavailable::NotInstalled;
    case ProcessEnd::StartFailed: return Unavailable::EngineError;
    case ProcessEnd::TimedOut: return Unavailable::TimedOut;
    case ProcessEnd::Cancelled: return Unavailable::Cancelled;
    case ProcessEnd::Exited: break;
    }
    if (o.exit_code != 0) return Unavailable::EngineError;
    return o.truncated ? Unavailable::BadReply : Unavailable::None;
}

}  // namespace sonora::assistant
