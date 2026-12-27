// SPDX-License-Identifier: GPL-3.0-or-later
//
// MCP over stdio (JSON-RPC 2.0, one message per line): initialize, ping,
// tools/list, tools/call, resources/list, resources/read and
// notifications/cancelled. stdout carries protocol only; diagnostics go to
// the log stream (stderr in the binary). The --jsonl mode serves the same
// registry without the MCP envelope, for scripts and conformance tests.
#pragma once

#include <cstddef>
#include <istream>
#include <ostream>
#include <set>
#include <string>

#include "../ssp/registry.h"

namespace sonora::agent::mcp {

enum class Framing { Mcp, Jsonl };

// JSON-RPC 2.0 error codes.
inline constexpr int kParseError = -32700;
inline constexpr int kInvalidRequest = -32600;
inline constexpr int kMethodNotFound = -32601;
inline constexpr int kInvalidParams = -32602;
inline constexpr int kResourceNotFound = -32002;

// The MCP revision answered when the client asks for one we do not know.
inline constexpr const char* kMcpRevision = "2025-06-18";

class Server {
public:
    static constexpr std::size_t kMaxLineBytes = std::size_t{1} << 20;

    Server(ssp::Registry& registry, Framing framing);

    // One input line in; false when no reply is due (a notification, a
    // blank line, a request the client cancelled). The fake client of the
    // tests drives this directly.
    bool handle(const std::string& line, std::string& reply);

    // Until stdin's EOF; returns the process exit code (0).
    int run(std::istream& in, std::ostream& out, std::ostream& log);

private:
    bool handle_mcp(const std::string& line, std::string& reply);
    bool handle_jsonl(const std::string& line, std::string& reply);
    json::Value dispatch(const std::string& method, const json::Value* params,
                         const json::Value& id, int& code, std::string& message);
    json::Value initialize(const json::Value* params);
    json::Value list_tools() const;
    json::Value list_resources() const;
    json::Value list_resource_templates() const;
    json::Value call_tool(const json::Value* params, int& code, std::string& message);
    json::Value read_resource(const json::Value* params, int& code,
                              std::string& message);
    void note_cancelled(const json::Value* params);

    ssp::Registry& registry_;
    Framing framing_;
    bool initialized_ = false;
    // Ids the client cancelled before their request arrived; bounded.
    std::set<std::string> cancelled_;
};

}  // namespace sonora::agent::mcp
