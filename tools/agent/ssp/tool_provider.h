// SPDX-License-Identifier: GPL-3.0-or-later
//
// The seam between the protocol server and whatever answers a tool
// (ai.agent_protocol §3.3). The MCP layer never knows the engine: read and
// write tools (slices T2, T3) are providers handed to the registry at
// construction, and the tests hand it fakes.
#pragma once

#include <string>
#include <vector>

#include <sonora/json/json.h>

namespace sonora::agent::ssp {

struct ToolSpec {
    std::string name;         // "session.read", "bus.add"
    std::string description;  // shown to the model; never session text
    json::Value input_schema; // JSON Schema object, checked before call()
};

struct ResourceSpec {
    std::string uri;  // "ssp://about"
    std::string name;
    std::string description;
    std::string mime_type = "application/json";
};

// A refusal is a result with is_error set and a `word` the model can act
// on (the policy words of policy/refusal.h, or a provider's own); it is not
// a protocol error, so the client shows it to the model instead of failing.
struct ToolResult {
    bool is_error = false;
    std::string word;      // empty on success
    std::string message;   // one line, names the limit or range
    json::Value data;      // structured result; session strings go here only
};

// Polled by a provider between steps of a long call (a measurement render).
class CallContext {
public:
    virtual ~CallContext() = default;
    virtual bool cancelled() const = 0;
};

class ToolProvider {
public:
    virtual ~ToolProvider() = default;

    virtual std::vector<ToolSpec> tools() const = 0;
    virtual std::vector<ResourceSpec> resources() const = 0;

    // Arguments already passed the tool's schema and the policy gate.
    virtual ToolResult call(const std::string& tool, const json::Value& args,
                            const CallContext& ctx) = 0;

    // False with `error` set when the uri is unknown or unreadable now.
    virtual bool read(const std::string& uri, json::Value& out,
                      std::string& error) = 0;
};

}  // namespace sonora::agent::ssp
