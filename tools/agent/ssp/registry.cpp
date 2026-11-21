// SPDX-License-Identifier: GPL-3.0-or-later
#include "registry.h"

#include "schema.h"

#include <utility>

namespace sonora::agent::ssp {

Registry::Registry(std::vector<ToolProvider*> providers, CallGate& gate)
    : providers_(std::move(providers)), gate_(gate) {
    for (ToolProvider* p : providers_) {
        for (auto& spec : p->tools()) {
            std::string why;
            if (tool_owner_.count(spec.name)) {
                if (error_.empty()) error_ = "tool " + spec.name + " registered twice";
                continue;
            }
            if (!check_schema(spec.input_schema, why) && error_.empty())
                error_ = "tool " + spec.name + " schema " + why;
            tool_owner_[spec.name] = p;
            tool_index_[spec.name] = tools_.size();
            tools_.push_back(std::move(spec));
        }
        for (auto& spec : p->resources()) {
            if (resource_owner_.count(spec.uri)) {
                if (error_.empty()) error_ = "resource " + spec.uri + " registered twice";
                continue;
            }
            resource_owner_[spec.uri] = p;
            resources_.push_back(std::move(spec));
        }
    }
}

bool Registry::valid(std::string& error) const {
    error = error_;
    return error_.empty();
}

Registry::CallStatus Registry::call(const std::string& tool,
                                    const json::Value& args,
                                    const CallContext& ctx, ToolResult& result) {
    const auto owner = tool_owner_.find(tool);
    if (owner == tool_owner_.end()) return CallStatus::UnknownTool;

    std::string why;
    if (!validate(tools_[tool_index_.at(tool)].input_schema, args, why)) {
        result = ToolResult{};
        result.is_error = true;
        result.word = kWordInvalidArguments;
        result.message = why;
        gate_.record(tool, result);
        return CallStatus::Ran;
    }
    const Admission admission = gate_.admit(tool, args);
    if (!admission.allowed) {
        result = ToolResult{};
        result.is_error = true;
        result.word = admission.word;
        result.message = admission.message;
        gate_.record(tool, result);
        return CallStatus::Ran;
    }
    result = owner->second->call(tool, args, ctx);
    gate_.record(tool, result);
    return CallStatus::Ran;
}

bool Registry::read(const std::string& uri, json::Value& out, std::string& error) {
    const auto owner = resource_owner_.find(uri);
    if (owner == resource_owner_.end()) {
        error = "unknown resource";
        return false;
    }
    return owner->second->read(uri, out, error);
}

}  // namespace sonora::agent::ssp
