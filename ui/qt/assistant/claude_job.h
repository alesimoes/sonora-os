// SPDX-License-Identifier: GPL-3.0-or-later
//
// One Claude request, start to finish, with no Qt in it (ADR-0307 §5): the
// session's features in, a reviewable list of steps or the reason there are
// none out. The runner (assistant_runner.h) puts it on a worker thread; a
// test calls it directly with a FakeTransport. It owns everything it needs
// by value, so it shares nothing with the interface thread while it blocks
// on the network.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "sonora/api/mix_assist.h"
#include "sonora/assistant/http_transport.h"
#include "sonora/assistant/settings.h"
#include "sonora/model/model.h"

namespace sonora::ui {

// Builds the real transport for `model`. Called on the worker, and only once
// the switch is on and a key is stored: while Claude is off nothing is
// constructed (ADR-0155 §1). May return null where this build has no network
// code; the request then answers NoTls, never clear text.
using TransportFactory =
    std::function<std::unique_ptr<assistant::HttpTransport>(const std::string& model)>;

// The intent field's cap (mix-assistant-window.md, open question 5).
constexpr std::size_t kMaxIntentChars = 300;

// At most kMaxIntentChars UTF-8 characters, cut on a character boundary.
std::string clamp_intent(const std::string& intent);

struct ClaudeJob {
    assistant::AssistantSettings settings;
    // Loaded by the interface thread, and only while the switch is on; empty
    // otherwise. Never copied into a body: the transport takes it apart.
    std::string key;
    // The operator's model name, handed to the factory with the request.
    std::string model;
    TransportFactory transport;
    // The engine's mix.features reply.
    std::string features_json;
    std::string intent;
    // The session the plan's values are read from.
    model::Snapshot at;
};

struct ClaudeAnswer {
    // None: `steps` holds Claude's plan. Anything else: why there is none.
    assistant::Unavailable why = assistant::Unavailable::None;
    // What is behind `why` (the parser's refusal, the size, the status): held
    // beside the reason, never instead of it.
    std::string detail;
    std::uint64_t base_revision = 0;
    // The same shape the native planners answer in: one member each, as
    // model/op_codec.h encodes it, so the engine checks one shape.
    std::vector<api::MixPlanStep> steps;
};

// Never throws; blocks for as long as the transport does.
ClaudeAnswer run_claude_job(const ClaudeJob& job);

enum class PreviewStatus {
    Ok,
    TooLarge,     // the body does not fit even with the reductions of ADR-0155 §3
    Unreadable,   // the features are not a bundle, or a name is not UTF-8
};

// The body build_request would send for these features, for "What is sent".
// Builds only: no transport, no key. `error` says why when it is not Ok.
PreviewStatus preview_request(const std::string& features_json, const std::string& intent,
                              std::size_t max_bytes, std::string& body, std::string& error);

// `text` re-indented for reading, token for token the same JSON.
std::string pretty_json(const std::string& text);

}  // namespace sonora::ui
