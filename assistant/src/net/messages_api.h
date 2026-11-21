// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Anthropic Messages API around the core's request (ADR-0307 §5, §6).
// The core builds the session description and parses a {"steps": [...]}
// reply; this decorator puts the description in a Messages request (model
// from settings, the fixed instruction) and hands the reply's text back as
// the body. It is itself an HttpTransport, so HttpTransport stays the one
// seam and the core neither knows nor cares which API carries it.
#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "sonora/assistant/http_transport.h"
#include "sonora/assistant/settings.h"

namespace sonora::assistant {

// A current default; the operator's settings may name another model.
constexpr const char* kDefaultClaudeModel = "claude-sonnet-4-5";

struct MessagesConfig {
    std::string model = kDefaultClaudeModel;
    int max_tokens = 2048;
    // The description itself is capped by the core; this refuses a caller
    // that skipped the core (ADR-0155 §3), before anything is sent.
    std::size_t max_request_bytes = kDefaultMaxRequestBytes;
};

// The instruction sent as "system": reply with JSON steps over kReplyOps only.
const std::string& messages_instruction();

// The Messages request body for one description; false when it cannot be
// written (the model name or description is not valid UTF-8).
bool wrap_messages_request(const MessagesConfig& cfg, const std::string& description,
                           std::string& body, std::string& error);

// The concatenated text blocks of a Messages reply; false when the reply is
// not a Messages response with text content.
bool unwrap_messages_reply(const std::string& body, std::string& text);

class MessagesTransport final : public HttpTransport {
public:
    // `inner` outlives this transport.
    MessagesTransport(MessagesConfig cfg, HttpTransport& inner)
        : cfg_(std::move(cfg)), inner_(inner) {}
    TransportStatus post(const Request& request, const std::string& key,
                         Response& out) override;

private:
    MessagesConfig cfg_;
    HttpTransport& inner_;
};

// What the interface builds when the operator opts in: the Messages API at
// the fixed endpoint over verified TLS, 30 s, no retry. `log` never
// receives the key or a body.
std::unique_ptr<HttpTransport> make_claude_transport(
    const std::string& model, std::function<void(const std::string&)> log);

}  // namespace sonora::assistant
