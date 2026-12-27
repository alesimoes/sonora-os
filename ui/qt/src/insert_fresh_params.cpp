// SPDX-License-Identifier: GPL-3.0-or-later
#include "insert_fresh_params.h"

#include <algorithm>
#include <string>

namespace sonora::ui {

namespace {

struct Fresh {
    const char* native;  // plugins/native/<name>
    const char* key;
    float value;
};
// The choices of the processors' kParams.
constexpr Fresh kFresh[] = {
    {"reverb", "space", 2.0f},     // Chamber
    {"delay", "character", 2.0f},  // Tape
    {"chorus", "voicing", 1.0f},   // Wide
};

}  // namespace

std::vector<model::ParamValue> fresh_insert_params(const api::PluginInfo& plugin) {
    if (plugin.format != api::PluginFormat::Lv2) return {};
    for (const Fresh& f : kFresh) {
        const std::string uri = std::string("urn:sonora:native:") + f.native;
        if (plugin.id != uri && plugin.id != uri + "-mono") continue;
        const bool has = std::any_of(plugin.params.begin(), plugin.params.end(),
                                     [&](const api::PluginParam& p) { return p.key == f.key; });
        if (has) return {{f.key, f.value}};
    }
    return {};
}

}  // namespace sonora::ui
