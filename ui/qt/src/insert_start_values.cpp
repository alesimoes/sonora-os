// SPDX-License-Identifier: GPL-3.0-or-later
#include "insert_start_values.h"

#include <algorithm>
#include <string>

#include "sonora/model/insert_start.h"

namespace sonora::ui {
namespace {

// Stepped parameters only: step / (steps - 1) of the entry's range is the same
// position for LV2's plain value and VST3's normalised one.
struct Start {
    const char* native;  // the processor's directory under plugins/native
    const char* plugin;  // its catalog name, for a format whose id is not the URI
    const char* key;     // LV2 symbol
    const char* name;    // the parameter's name: a VST3 key is a number
    int step, last;
};
constexpr Start kStarts[] = {
    // Level-independent detection, and a cut that takes the whole of an "s".
    {"deesser", "AS De-esser", "detect", "Detection", 1, 1},
    {"deesser", "AS De-esser", "shape", "Cut shape", 1, 1},
    // 60 Hz: at the port default, 20 Hz, LOW BOOST is under a kick and a bass.
    {"passiveeq", "AS Tube EQ", "lf_freq", "Low frequency", 2, 3},
};

bool is(const api::PluginInfo& p, const Start& s) {
    const std::string uri = std::string("urn:sonora:native:") + s.native;
    if (p.id == uri || p.id == uri + "-mono") return true;
    return p.vendor == "Sonora" && (p.name == s.plugin || p.name == std::string(s.plugin) + " (mono)");
}

}  // namespace

std::vector<model::ParamValue> insert_start_values(const api::PluginInfo& plugin) {
    std::vector<model::ParamValue> out;
    for (const Start& s : kStarts) {
        if (!is(plugin, s)) continue;
        const auto at = std::find_if(plugin.params.begin(), plugin.params.end(), [&](const api::PluginParam& p) {
            return p.key == s.key || (plugin.format != api::PluginFormat::Lv2 && p.name == s.name);
        });
        if (at == plugin.params.end()) continue;
        out.push_back({at->key, at->min + (at->max - at->min) * static_cast<float>(s.step) / static_cast<float>(s.last)});
    }
    return out;
}

std::vector<model::ParamValue> new_insert_params(const api::PluginInfo& plugin, const model::PluginRef& ref,
                                                 const model::SessionKey& key) {
    std::vector<model::ParamValue> out = insert_start_values(plugin);
    for (model::ParamValue& v : model::new_insert_params(ref, key)) out.push_back(std::move(v));
    return out;
}

}  // namespace sonora::ui
