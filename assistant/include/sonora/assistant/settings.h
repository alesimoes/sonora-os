// SPDX-License-Identifier: GPL-3.0-or-later
//
// The operator's switch and why the assistant cannot answer (ADR-0155 §1).
// Off by default: a fresh install, a reset or an unreadable settings file
// all leave Claude off, and while it is off no transport is even called.
#pragma once

#include <cstddef>

namespace sonora::assistant {

// Large enough for a 64-track session's features, small enough that a
// request never surprises the operator's bill (ADR-0155 §3).
constexpr std::size_t kDefaultMaxRequestBytes = 64 * 1024;

struct AssistantSettings {
    bool enabled = false;
    std::size_t max_request_bytes = kDefaultMaxRequestBytes;
};

// Why only native suggestions are shown. The UI prints the reason; a
// missing Claude plan never looks like "Claude had nothing to say".
enum class Unavailable {
    None,          // available
    SwitchedOff,   // the operator has not opted in
    NoKey,         // opted in, no key stored
    Offline,       // no route to the API
    BadKey,        // the API refused the key (401/403)
    ApiError,      // any other HTTP or transport failure
    TooLarge,      // the bundle does not fit max_request_bytes
    BadReply,      // the reply did not parse into a plan
    NoTls,         // this build has no TLS; nothing is ever sent in clear
    // Local Claude Code engine (ADR-0332 §4). Appended so existing values keep
    // their numbers; NoKey/BadKey/NoTls/ApiError leave with the network code (R1).
    NotInstalled,  // `claude` not found on PATH, or older than the minimum
    NotLoggedIn,   // Claude Code installed but not logged in
    TimedOut,      // the request ran past its time limit and was stopped
    Cancelled,     // the operator cancelled the request
    EngineError,   // the CLI exited non-zero; its stderr first line is shown
    NotEntitled,   // logged in, but the account's plan does not include Claude Code
};

// Shown with every local-engine state: the feature is optional, runs the
// operator's own Claude Code and account, and nothing else in Sonora depends
// on it. There is no fallback (no API, no key).
constexpr const char* kClaudeOptionalNote =
    "Optional feature: it runs your own Claude Code, installed and logged in with an "
    "account that has access. The rest of Sonora does not depend on it.";

// Short, operator-facing text for each reason: a static string, never null.
inline const char* unavailable_text(Unavailable why) noexcept {
    switch (why) {
    case Unavailable::None: return "Claude available";
    case Unavailable::SwitchedOff: return "Claude is off (Settings)";
    case Unavailable::NoKey: return "Claude: no API key stored";
    case Unavailable::Offline: return "Claude: offline, native suggestions only";
    case Unavailable::BadKey: return "Claude: the API refused the key";
    case Unavailable::ApiError: return "Claude: API error, native suggestions only";
    case Unavailable::TooLarge: return "Claude: session too large to describe";
    case Unavailable::BadReply: return "Claude: reply refused, native suggestions only";
    case Unavailable::NoTls: return "Claude: this build has no TLS";
    case Unavailable::NotInstalled:
        return "Your Claude Code was not found (claude not on PATH); native suggestions only";
    case Unavailable::NotLoggedIn:
        return "Your Claude Code is not logged in: open a terminal and run claude once";
    case Unavailable::TimedOut: return "Claude: no answer in time, request stopped";
    case Unavailable::Cancelled: return "Claude: request cancelled";
    case Unavailable::EngineError:
        return "Your Claude Code reported an error; native suggestions only";
    case Unavailable::NotEntitled:
        return "Your Claude account does not include Claude Code; native suggestions only";
    }
    return "Claude: unavailable";
}

}  // namespace sonora::assistant
