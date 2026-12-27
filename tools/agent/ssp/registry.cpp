// SPDX-License-Identifier: GPL-3.0-or-later
#include "registry.h"

#include "refusal.h"
#include "schema.h"

#include <utility>

namespace sonora::agent::ssp {
namespace {

ToolResult refused(const std::string& word, const std::string& message) {
    ToolResult r;
    r.is_error = true;
    r.word = word;
    r.message = message;
    return r;
}

}  // namespace

std::string mcp_tool_name(const std::string& ssp_id) {
    std::string name = ssp_id;
    for (char& c : name)
        if (c == '.') c = '_';
    return name;
}

Registry::Registry(std::vector<ToolProvider*> providers, CallGate& gate)
    : providers_(std::move(providers)), gate_(gate) {
    for (ToolProvider* p : providers_) {
        for (auto& spec : p->tools()) add_tool(p, std::move(spec));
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

void Registry::add_tool(ToolProvider* p, ToolSpec spec) {
    if (tool_owner_.count(spec.name)) {
        if (error_.empty()) error_ = "tool " + spec.name + " registered twice";
        return;
    }
    const std::string mcp = mcp_tool_name(spec.name);
    if (mcp_to_id_.count(mcp)) {
        if (error_.empty())
            error_ = "tools " + mcp_to_id_[mcp] + " and " + spec.name + " share the MCP name " + mcp;
        return;
    }
    std::string why;
    if (!check_schema(spec.input_schema, why) && error_.empty())
        error_ = "tool " + spec.name + " schema " + why;
    mcp_to_id_[mcp] = spec.name;
    tool_owner_[spec.name] = p;
    tool_index_[spec.name] = tools_.size();
    tools_.push_back(std::move(spec));
}

bool Registry::valid(std::string& error) const {
    error = error_;
    return error_.empty();
}

std::string Registry::id_of_mcp_name(const std::string& mcp_name) const {
    const auto it = mcp_to_id_.find(mcp_name);
    return it == mcp_to_id_.end() ? std::string() : it->second;
}

Registry::CallStatus Registry::call(const std::string& tool, const json::Value& args,
                                    const CallContext& ctx, ToolResult& result) {
    const auto owner = tool_owner_.find(tool);
    if (owner == tool_owner_.end()) return CallStatus::UnknownTool;
    const ToolSpec& spec = tools_[tool_index_.at(tool)];

    std::string why;
    if (!validate(spec.input_schema, args, why)) {
        result = refused(kWordInvalidArguments, why);
        gate_.record(spec, result);
        return CallStatus::Ran;
    }
    const Admission admission = gate_.admit(spec, args);
    if (!admission.allowed) {
        result = refused(admission.word, admission.message);
        gate_.record(spec, result);
        return CallStatus::Ran;
    }
    result = owner->second->call(tool, args, ctx);
    gate_.record(spec, result);
    return CallStatus::Ran;
}

bool Registry::read(const std::string& uri, json::Value& out, std::string& error) {
    // A query names a page of the same resource; its owner reads it.
    const auto owner = resource_owner_.find(uri.substr(0, uri.find('?')));
    if (owner == resource_owner_.end()) {
        error = "unknown resource";
        return false;
    }
    return owner->second->read(uri, out, error);
}

}  // namespace sonora::agent::ssp
