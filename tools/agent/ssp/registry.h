// SPDX-License-Identifier: GPL-3.0-or-later
//
// The ssp/1 tool and resource registry: one name -> one provider, every
// call checked against the tool's schema and the gate before it runs.
// Providers and the gate are injected and outlive the registry.
#pragma once

#include <map>
#include <string>
#include <vector>

#include "call_gate.h"
#include "tool_provider.h"

namespace sonora::agent::ssp {

// The MCP tool name of an ssp id: every '.' becomes '_' (ADR-0341 §5,
// docs/protocol/ssp/README.md "Tool names"): "send.add" -> "send_add".
std::string mcp_tool_name(const std::string& ssp_id);

class Registry {
public:
    enum class CallStatus { Ran, UnknownTool };

    Registry(std::vector<ToolProvider*> providers, CallGate& gate);

    // False when two providers claim one name, two ids map to one MCP name,
    // or a schema uses a keyword the validator does not support; the
    // server refuses to start then.
    bool valid(std::string& error) const;

    const std::vector<ToolSpec>& tools() const { return tools_; }
    const std::vector<ResourceSpec>& resources() const { return resources_; }

    // The ssp id of an MCP tool name, empty when none.
    std::string id_of_mcp_name(const std::string& mcp_name) const;

    // `tool` is the ssp id. UnknownTool leaves `result` untouched: a
    // protocol error, not a refusal. Schema failures and gate refusals come
    // back as Ran with result.is_error set and nothing reaching the
    // provider.
    CallStatus call(const std::string& tool, const json::Value& args,
                    const CallContext& ctx, ToolResult& result);

    bool read(const std::string& uri, json::Value& out, std::string& error);

private:
    void add_tool(ToolProvider* p, ToolSpec spec);

    std::vector<ToolProvider*> providers_;
    CallGate& gate_;
    std::vector<ToolSpec> tools_;
    std::vector<ResourceSpec> resources_;
    std::map<std::string, std::size_t> tool_index_;      // -> tools_ index
    std::map<std::string, ToolProvider*> tool_owner_;
    std::map<std::string, std::string> mcp_to_id_;
    std::map<std::string, ToolProvider*> resource_owner_;
    std::string error_;
};

}  // namespace sonora::agent::ssp
