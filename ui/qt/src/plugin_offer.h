// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which catalog entries the operator is offered, in the chooser and the
// plug-in manager. Only the lists are filtered: the catalog, the engine and a
// saved session's inserts still resolve every id. Pure.
#pragma once

#include <string>
#include <vector>

#include "plugin_format_choice.h"
#include "sonora/api/messages.h"

namespace sonora::ui {

// The LV2 specification's examples (Debian's lv2-examples, which the host's
// tests load) and Sonora's own host-test plug-ins: by URI, since their names
// and vendors are not theirs alone.
inline bool is_example_plugin(const api::PluginInfo& p) {
    for (const char* prefix : {"http://lv2plug.in/plugins/eg-", "urn:sonora:test#"}) {
        if (p.id.rfind(prefix, 0) == 0) return true;
    }
    return false;
}

// A processor of ours, stereo or mono, by its LV2 URI or, for a VST3 class id,
// by its vendor and name.
inline bool is_native_plugin(const api::PluginInfo& p, const std::string& native, const std::string& name) {
    const std::string uri = "urn:sonora:native:" + native;
    return p.id == uri || p.id == uri + "-mono" ||
           (p.vendor == "Sonora" && (p.name == name || p.name == name + " (mono)"));
}

// replaced[i] is true when plugins[i] is one of ours that another of ours took
// the place of, and that one is there to use: AS Vocal Balance, by AS
// Resonance (ADR-0397). Without it the old one is offered as before.
inline std::vector<bool> replaced_plugins(const std::vector<api::PluginInfo>& plugins) {
    std::vector<bool> replaced(plugins.size(), false);
    const auto stands_in = [&](const api::PluginInfo& old) {
        for (const api::PluginInfo& p : plugins) {
            if (p.usable && p.inputs == old.inputs && p.outputs == old.outputs &&
                is_native_plugin(p, "resonance", "AS Resonance"))
                return true;
        }
        return false;
    };
    for (std::size_t i = 0; i < plugins.size(); ++i)
        replaced[i] = is_native_plugin(plugins[i], "vocal_balance", "AS Vocal Balance") && stands_in(plugins[i]);
    return replaced;
}

// withheld[i] is true when plugins[i] is never offered: an example, one that
// was replaced, or the twin in the other format of a plug-in already offered.
inline std::vector<bool> withheld_plugins(const std::vector<api::PluginInfo>& plugins) {
    std::vector<bool> withheld = format_twin_yields(plugins);
    const std::vector<bool> replaced = replaced_plugins(plugins);
    for (std::size_t i = 0; i < plugins.size(); ++i) {
        if (replaced[i] || is_example_plugin(plugins[i])) withheld[i] = true;
    }
    return withheld;
}

}  // namespace sonora::ui
