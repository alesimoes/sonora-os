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

class Registry {
public:
    enum class CallStatus { Ran, UnknownTool };

    Registry(std::vector<ToolProvider*> providers, CallGate& gate);

    // False when two providers claim one name or a schema uses a keyword
    // the validator does not support; the server refuses to start then.
    bool valid(std::string& error) const;

    const std::vector<ToolSpec>& tools() const { return tools_; }
    const std::vector<ResourceSpec>& resources() const { return resources_; }

    // UnknownTool leaves `result` untouched: a protocol error, not a
    // refusal. Schema failures and gate refusals come back as Ran with
    // result.is_error set and nothing reaching the provider.
    CallStatus call(const std::string& tool, const json::Value& args,
                    const CallContext& ctx, ToolResult& result);

    bool read(const std::string& uri, json::Value& out, std::string& error);

private:
    std::vector<ToolProvider*> providers_;
    CallGate& gate_;
    std::vector<ToolSpec> tools_;
    std::vector<ResourceSpec> resources_;
    std::map<std::string, std::size_t> tool_index_;      // -> tools_ index
    std::map<std::string, ToolProvider*> tool_owner_;
    std::map<std::string, ToolProvider*> resource_owner_;
    std::string error_;
};

// The refusal word for arguments that fail their schema.
inline constexpr const char* kWordInvalidArguments = "invalid-arguments";

}  // namespace sonora::agent::ssp
