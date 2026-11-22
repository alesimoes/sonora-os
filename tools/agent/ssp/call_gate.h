// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the registry asks before a tool runs and tells after it ran. The
// policy module implements it (ADR-0338: limits are enforced in the server
// as well as in the engine); the registry does not know the limits.
#pragma once

#include <string>

#include <sonora/json/json.h>

#include "tool_provider.h"

namespace sonora::agent::ssp {

struct Admission {
    bool allowed = true;
    std::string word;     // refusal word when !allowed
    std::string message;  // names the limit
};

class CallGate {
public:
    virtual ~CallGate() = default;
    // Called after the schema check, before the provider. The spec carries
    // the tool's kind, ops and limited fields from its schema file.
    virtual Admission admit(const ToolSpec& tool, const json::Value& args) = 0;
    // Called with the provider's result, refusals included.
    virtual void record(const ToolSpec& tool, const ToolResult& result) = 0;
};

// Admits everything: the registry's default and the tests' baseline.
class OpenGate final : public CallGate {
public:
    Admission admit(const ToolSpec&, const json::Value&) override { return {}; }
    void record(const ToolSpec&, const ToolResult&) override {}
};

}  // namespace sonora::agent::ssp
