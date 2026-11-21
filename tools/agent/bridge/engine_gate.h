// SPDX-License-Identifier: GPL-3.0-or-later
//
// The hello gate as a CallGate in front of the policy: no engine, or an
// engine without agent.control, refuses every tool with a word the model
// can report instead of a stack of failed writes.
#pragma once

#include "../policy/refusal.h"
#include "../ssp/call_gate.h"
#include "engine_link.h"

namespace sonora::agent::bridge {

class EngineGate final : public ssp::CallGate {
public:
    EngineGate(const EngineLink& link, ssp::CallGate& next)
        : link_(link), next_(next) {}

    ssp::Admission admit(const std::string& tool, const json::Value& args) override {
        if (!link_.connected())
            return {false, policy::kWordEngineTooOld, "Sonora's engine is not running"};
        if (!link_.has_capability(kAgentCapability))
            return {false, policy::kWordEngineTooOld,
                    "this engine does not offer agent.control; update Sonora"};
        return next_.admit(tool, args);
    }
    void record(const std::string& tool, const ssp::ToolResult& r) override {
        next_.record(tool, r);
    }

private:
    const EngineLink& link_;
    ssp::CallGate& next_;
};

}  // namespace sonora::agent::bridge
