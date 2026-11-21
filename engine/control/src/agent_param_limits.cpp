// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/agent_param_limits.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace sonora {

namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

bool named(const api::PluginParam& p, const char* word) {
    return lower(p.name).find(word) != std::string::npos ||
           lower(p.key).find(word) != std::string::npos;
}

const api::PluginParam* find_param(const api::PluginInfo& info, const std::string& key) {
    for (const api::PluginParam& p : info.params) {
        if (p.key == key) return &p;
    }
    return nullptr;
}

}  // namespace

bool agent_param_limit(const api::PluginParam& p, InsertOwner owner, api::AgentLimit& out) {
    const std::string unit = lower(p.unit);
    if (unit == "dbtp" || (unit == "db" && named(p, "ceiling"))) {
        out = api::AgentLimit::LimiterCeiling;
        return true;
    }
    if (unit == "db" && (named(p, "makeup") || named(p, "make-up") || named(p, "make up"))) {
        out = api::AgentLimit::MakeupGain;
        return true;
    }
    if (unit == "db" && !p.curve_source.empty()) {
        out = owner == InsertOwner::Master ? api::AgentLimit::MasterEqGain : api::AgentLimit::EqGain;
        return true;
    }
    if (unit == "%" && (named(p, "wet") || named(p, "mix"))) {
        out = owner == InsertOwner::Return ? api::AgentLimit::ReturnWet : api::AgentLimit::InsertWet;
        return true;
    }
    return false;
}

const model::Insert* find_agent_insert(const model::Snapshot& s, model::Id id, InsertOwner& owner) {
    for (const auto& t : s.edit->tracks) {
        for (const model::Insert& in : t->inserts) {
            if (in.id == id) {
                owner = InsertOwner::Track;
                return &in;
            }
        }
    }
    for (const model::Bus& b : s.edit->buses) {
        for (const model::Insert& in : b.inserts) {
            if (in.id == id) {
                owner = InsertOwner::Return;
                return &in;
            }
        }
    }
    for (const model::Insert& in : s.edit->master_inserts) {
        if (in.id == id) {
            owner = InsertOwner::Master;
            return &in;
        }
    }
    owner = InsertOwner::Unknown;
    return nullptr;
}

bool check_agent_params(api::AgentProfile profile, const model::SetInsertParams& op,
                        InsertOwner owner, model::PluginFormat format,
                        const api::PluginInfo* info, std::string& why) {
    for (const model::ParamValue& v : op.params) {
        if (!std::isfinite(v.value)) {
            why = std::string(api::kAgentPolicy) + ": " + v.key + " is not a number";
            return false;
        }
        const api::PluginParam* p = info != nullptr ? find_param(*info, v.key) : nullptr;
        if (p == nullptr) continue;
        if (v.value < std::min(p->min, p->max) || v.value > std::max(p->min, p->max)) {
            why = std::string(api::kAgentPolicy) + ": " + p->name + " outside its range";
            return false;
        }
        api::AgentLimit limit;
        if (format != model::PluginFormat::Lv2 || !agent_param_limit(*p, owner, limit)) continue;
        if (!api::check_agent_value(profile, limit, v.value, why)) return false;
    }
    return true;
}

}  // namespace sonora
