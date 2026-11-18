// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/model/key_follow.h"

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "sonora/model/insert_strips.h"
#include "tuner_vst3.h"

namespace sonora::model {

namespace {

bool is_vst3_tuner(const PluginRef& plugin) {
    if (plugin.format != PluginFormat::Vst3) return false;
    for (const auto& c : tuner_vst3::kClasses) {
        if (plugin.id == c.class_id) return true;
    }
    return false;
}

void set_value(std::vector<ParamValue>& params, const std::string& key, float value) {
    const auto at = std::find_if(params.begin(), params.end(),
                                 [&](const ParamValue& p) { return p.key == key; });
    if (at != params.end()) {
        at->value = value;
    } else {
        params.push_back({key, value});
    }
}

}  // namespace

bool follows_session_key(const PluginRef& plugin) {
    return (plugin.format == PluginFormat::Lv2 &&
            (plugin.id == kTunerUri || plugin.id == kTunerMonoUri)) ||
           is_vst3_tuner(plugin);
}

std::vector<ParamValue> tuner_key_params(const PluginRef& plugin, const SessionKey& key) {
    if (!key.set || !follows_session_key(plugin)) return {};
    const float tonic = static_cast<float>(key.tonic);
    const float scale = key.mode == KeyMode::Minor ? kTunerScaleMinor : kTunerScaleMajor;
    if (plugin.format == PluginFormat::Lv2) {
        return {{kTunerKeyParam, tonic}, {kTunerScaleParam, scale}};
    }
    // VST3 stepped parameters are normalised as plain / max (tuner_vst3.h).
    return {{std::to_string(tuner_vst3::kKeyParamId), tonic / tuner_vst3::kKeyMax},
            {std::to_string(tuner_vst3::kScaleParamId), scale / tuner_vst3::kScaleMax}};
}

bool session_key_operation(const Snapshot& doc, const SessionKey& key, Operation& out,
                           std::string& why) {
    if (doc.settings.key == key) {
        why = key.set ? "the session key is already " + session_key_text(key)
                      : "the session has no key already";
        return false;
    }
    Compound c;
    c.label = "Session Key";
    SetSettings settings{doc.settings};
    settings.settings.key = key;
    c.ops.push_back(std::move(settings));
    for (const auto& strip : insert_chain_strips(*doc.edit)) {
        for (const Insert& in : strip->inserts) {
            const std::vector<ParamValue> values = tuner_key_params(in.plugin, key);
            if (values.empty()) continue;   // not a tuner, or the key is cleared
            const InsertMix* m = doc.mix.find_insert(in.id);
            SetInsertParams set{in.id, m ? m->params : std::vector<ParamValue>{}};
            for (const ParamValue& v : values) set_value(set.params, v.key, v.value);
            c.ops.push_back(std::move(set));
        }
    }
    if (c.ops.size() > kMaxCompoundMembers) {
        why = "the session holds " + std::to_string(c.ops.size() - 1) +
              " tuners; one key change sets at most " + std::to_string(kMaxCompoundMembers - 1);
        return false;
    }
    out = Operation{std::move(c)};
    return true;
}

}  // namespace sonora::model
