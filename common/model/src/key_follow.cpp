// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/model/key_follow.h"

#include <algorithm>
#include <memory>
#include <vector>

#include "sonora/model/insert_strips.h"

namespace sonora::model {

namespace {

void set_value(std::vector<ParamValue>& params, const char* key, float value) {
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
    return plugin.format == PluginFormat::Lv2 &&
           (plugin.id == kTunerUri || plugin.id == kTunerMonoUri);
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
    if (key.set) {
        const float scale = key.mode == KeyMode::Minor ? kTunerScaleMinor : kTunerScaleMajor;
        for (const auto& strip : insert_chain_strips(*doc.edit)) {
            for (const Insert& in : strip->inserts) {
                if (!follows_session_key(in.plugin)) continue;
                const InsertMix* m = doc.mix.find_insert(in.id);
                SetInsertParams set{in.id, m ? m->params : std::vector<ParamValue>{}};
                set_value(set.params, kTunerKeyParam, static_cast<float>(key.tonic));
                set_value(set.params, kTunerScaleParam, scale);
                c.ops.push_back(std::move(set));
            }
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
