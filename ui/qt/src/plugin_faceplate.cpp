// SPDX-License-Identifier: GPL-3.0-or-later
#include "plugin_faceplate.h"

#include <algorithm>

namespace sonora::ui {
namespace {

// The LV2 bundles' URI (plugins/native/format/CMakeLists.txt).
constexpr const char* kNativeUri = "urn:sonora:native:";

bool has_param(const api::PluginInfo& p, const std::string& key) {
    return std::any_of(p.params.begin(), p.params.end(), [&](const api::PluginParam& q) { return q.key == key; });
}

// A VST3 entry's id is a class id, so there the vendor and the name decide.
bool is_native(const api::PluginInfo& p, const Faceplate& f) {
    if (p.id == std::string(kNativeUri) + f.native) return true;
    return p.vendor == "Sonora" && p.name == f.name;
}

}  // namespace

const std::vector<Faceplate>& faceplates() {
    static const std::vector<Faceplate> all = {
        {"lume", "opto", "Sonora Opto", "SN-LUME", {"peak_reduction", "gain", "mode"}},
        {"talon", "fet", "Sonora FET", "SN-TALON", {"input", "output", "attack", "release", "ratio"}},
        {"aurea", "passiveeq", "Sonora Passive EQ", "SN-AUREA",
         {"lf_boost", "lf_atten", "lf_freq", "hf_boost", "hf_q", "hf_freq", "hf_atten", "hf_atten_freq"}},
    };
    return all;
}

const Faceplate* faceplate_for(const api::PluginInfo& p) {
    for (const Faceplate& f : faceplates()) {
        if (!is_native(p, f)) continue;
        const bool whole = std::all_of(f.required.begin(), f.required.end(),
                                       [&](const std::string& key) { return has_param(p, key); });
        return whole ? &f : nullptr;
    }
    return nullptr;
}

}  // namespace sonora::ui
