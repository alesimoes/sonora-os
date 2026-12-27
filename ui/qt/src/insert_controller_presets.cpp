// SPDX-License-Identifier: GPL-3.0-or-later
//
// InsertController: many values at once as one edit-undo step (ADR-0393).
// Nothing is sent to the plug-in here, unlike a drag: the engine posts what
// changed in the document to the running chain, for the load and for its undo.
#include <algorithm>
#include <utility>

#include "insert_controller.h"
#include "insert_preset_view.h"
#include "sonora/model/preset_step.h"

namespace sonora::ui {

using namespace model;

namespace {

void set_value(std::vector<ParamValue>& params, const std::string& key, float v) {
    const auto it = std::find_if(params.begin(), params.end(), [&](const ParamValue& p) { return p.key == key; });
    if (it != params.end()) it->value = v;
    else params.push_back(ParamValue{key, v});
}

}  // namespace

std::map<std::string, float> InsertController::values_of(Id insert) const {
    std::map<std::string, float> out;
    if (const api::PluginInfo* plugin = plugin_of(insert))
        for (const api::PluginParam& p : plugin->params)
            if ((p.flags & api::kParamPastCap) == 0) out[p.key] = value(insert, p);
    return out;
}

bool InsertController::load_values(Id insert, const std::string& name, const std::map<std::string, float>& values,
                                   std::string& why) {
    if (gesture_insert_ != kNoId) {
        why = "finish moving the control first";
        return false;
    }
    if (find(insert) == nullptr) {
        why = "that insert is gone";
        return false;
    }
    const api::PluginInfo* plugin = plugin_of(insert);
    if (plugin == nullptr) {
        why = "the plugin is not in the engine's catalog, so its parameters are unknown";
        return false;
    }
    std::vector<ParamValue> before;
    if (const InsertMix* m = snapshot().mix.find_insert(insert)) before = m->params;
    std::vector<ParamValue> after = before;
    bool changed = false;
    for (const api::PluginParam& p : plugin->params) {
        const auto it = values.find(p.key);
        if (it == values.end() || (p.flags & api::kParamPastCap) != 0) continue;
        const float was = value(insert, p), v = held_value(p, it->second);
        changed = changed || was != v;
        // A value the document never held is written on both sides, so undo
        // has something to go back to.
        set_value(before, p.key, was);
        set_value(after, p.key, v);
    }
    if (!changed) return true;
    return doc_.submit(Operation(preset_step(insert, name, std::move(before), std::move(after))), why);
}

}  // namespace sonora::ui
