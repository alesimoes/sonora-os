// SPDX-License-Identifier: GPL-3.0-or-later
#include "new_insert_params.h"

#include <algorithm>
#include <string>
#include <utility>

#include "insert_fresh_params.h"
#include "insert_start_values.h"
#include "sonora/model/insert_start.h"

namespace sonora::ui {
namespace {

struct Seed {
    const char* native;  // the processor's directory under plugins/native
    const char* key;
    float value;
};

// AS Stereo Lock: the proportional law. AS Bass Mono: the slope that never
// turns the side over (Clean, choice 4), tuned to the dial. AS Reverb: early
// reflections that follow Size.
constexpr Seed kSeeds[] = {
    {"stereo_lock", "law", 1.0f},
    {"bass_mono", "slope", 4.0f},
    {"bass_mono", "clean_law", 1.0f},
    {"reverb", "early_pattern", 1.0f},
};

bool has_all(const api::PluginInfo& p, const std::string& native) {
    for (const Seed& s : kSeeds) {
        if (native != s.native) continue;
        if (std::none_of(p.params.begin(), p.params.end(), [&](const api::PluginParam& q) { return q.key == s.key; }))
            return false;
    }
    return true;
}

}  // namespace

std::vector<model::ParamValue> new_insert_params(const api::PluginInfo& plugin, const model::PluginRef& ref,
                                                 const model::SessionKey& key) {
    std::vector<model::ParamValue> out = model::new_insert_params(ref, key);
    for (model::ParamValue& v : insert_start_values(plugin)) out.push_back(std::move(v));
    for (model::ParamValue& v : fresh_insert_params(plugin)) out.push_back(std::move(v));
    for (const Seed& s : kSeeds) {
        // LV2 only: a VST3 entry is keyed by numbers, and keeps the old law.
        const std::string uri = std::string("urn:sonora:native:") + s.native;
        if (plugin.id != uri && plugin.id != uri + "-mono") continue;
        if (has_all(plugin, s.native)) out.push_back({s.key, s.value});
    }
    return out;
}

}  // namespace sonora::ui
