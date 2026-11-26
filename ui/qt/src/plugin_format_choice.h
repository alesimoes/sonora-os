// SPDX-License-Identifier: GPL-3.0-or-later
//
// One plug-in offered in two formats (our native suite is built as LV2 and
// VST3 from one codebase) is listed once. LV2 is the format Sonora hosts
// first, so it is the one kept; the VST3 twin stands in only when the LV2 one
// cannot be used. Pure: it reads the catalog and says which entries yield.
#pragma once

#include <cctype>
#include <string>
#include <vector>

#include "sonora/api/messages.h"

namespace sonora::ui {

inline std::string format_twin_key(const api::PluginInfo& p) {
    std::string k;
    for (const std::string* s : {&p.name, &p.vendor}) {
        for (const char c : *s) k += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        k += '\n';
    }
    // A mono build and a stereo one are two plug-ins, not two formats.
    k += std::to_string(p.inputs) + ":" + std::to_string(p.outputs);
    return k;
}

// yields[i] is true when plugins[i] has a twin in the other format that is
// preferred over it.
inline std::vector<bool> format_twin_yields(const std::vector<api::PluginInfo>& plugins) {
    std::vector<bool> yields(plugins.size(), false);
    for (std::size_t i = 0; i < plugins.size(); ++i) {
        if (plugins[i].name.empty()) continue;
        const std::string key = format_twin_key(plugins[i]);
        for (std::size_t j = 0; j < plugins.size(); ++j) {
            if (i == j || plugins[i].format == plugins[j].format || format_twin_key(plugins[j]) != key) continue;
            const bool j_is_lv2 = plugins[j].format == api::PluginFormat::Lv2;
            // LV2 wins, unless only the VST3 twin can be used.
            const bool j_wins = j_is_lv2 ? (plugins[j].usable || !plugins[i].usable)
                                         : (!plugins[i].usable && plugins[j].usable);
            if (j_wins) {
                yields[i] = true;
                break;
            }
        }
    }
    return yields;
}

}  // namespace sonora::ui
