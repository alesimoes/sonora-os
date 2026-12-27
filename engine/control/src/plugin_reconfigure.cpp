// SPDX-License-Identifier: GPL-3.0-or-later
#include "plugin_reconfigure.h"

#include <algorithm>

#include "sonora/json/json.h"

namespace sonora {

std::vector<uint32_t> reconfiguring_params(const std::string& descriptor_json,
                                           const std::vector<plugin::probe::Param>& params) {
    std::vector<uint32_t> out;
    json::Value root;
    json::Error err;
    if (descriptor_json.empty() || !json::parse(descriptor_json, root, err) || !root.is_object()) return out;
    const json::Value* list = root.find("params");
    if (list == nullptr || !list->is_array()) return out;
    const auto text_of = [](const json::Value* v) { return v != nullptr && v->is_string() ? v->text() : std::string(); };
    for (const json::Value& o : list->items()) {
        if (!o.is_object()) continue;
        const json::Value* flag = o.find("reconfigures");
        if (flag == nullptr || !flag->is_bool() || !flag->as_bool()) continue;
        const std::string id = text_of(o.find("id"));
        const std::string name = text_of(o.find("name"));
        auto at = params.end();
        if (!id.empty())
            at = std::find_if(params.begin(), params.end(), [&](const plugin::probe::Param& p) { return p.key == id; });
        if (at == params.end() && !name.empty())
            at = std::find_if(params.begin(), params.end(),
                              [&](const plugin::probe::Param& p) { return p.name == name; });
        if (at == params.end()) continue;
        const uint32_t index = uint32_t(at - params.begin());
        if (std::find(out.begin(), out.end(), index) == out.end()) out.push_back(index);
    }
    return out;
}

uint32_t reconfigure_settle_frames(uint32_t sample_rate) { return std::max(sample_rate / 10, 1u); }

bool ReconfigureGate::waiting(const Values& prepared, const Values& wanted) const {
    return wanted != prepared && !(failed_ && wanted == failed_values_);
}

bool ReconfigureGate::due(const Values& prepared, const Values& wanted, uint64_t now_ms) {
    if (!waiting(prepared, wanted)) {
        counting_ = false;
        return false;
    }
    if (!counting_ || wanted != wanted_) {
        wanted_ = wanted;
        since_ms_ = now_ms;
        counting_ = true;
        return false;
    }
    return now_ms - since_ms_ >= kSettleMs;
}

void ReconfigureGate::fail(const Values& wanted) {
    failed_values_ = wanted;
    failed_ = true;
    counting_ = false;
}

void ReconfigureGate::reset() {
    wanted_.clear();
    failed_values_.clear();
    counting_ = false;
    failed_ = false;
}

}  // namespace sonora
