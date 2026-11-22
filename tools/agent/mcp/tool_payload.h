// SPDX-License-Identifier: GPL-3.0-or-later
//
// The one result shape both framings return for a tool:
//   {"ok": true, "data": ...}  or  {"ok": false, "word": ..., "message": ...}
#pragma once

#include <string>

#include "../ssp/tool_provider.h"

namespace sonora::agent::mcp {

// The server reads one request at a time, so a call cannot be cancelled
// while it runs; a long provider call (a measurement render) gets a live
// context when the server grows a reader thread.
class NeverCancelled final : public ssp::CallContext {
public:
    bool cancelled() const override { return false; }
};

json::Value tool_payload(const ssp::ToolResult& result);

// A --jsonl reply for a line that is not a request.
std::string jsonl_error(const std::string& message);

}  // namespace sonora::agent::mcp
