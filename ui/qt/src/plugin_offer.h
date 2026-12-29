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

// Retired (owner, 2026-12-27; plan native-finishers-v2): AS Tonal Trim and AS
// Mastering take their place. An LV2 is known by its URI, a VST3 by its vendor
// and name, since its id is a class number. Not offered once the replacement is
// there (below), still installed and still resolved by id: a session that has
// one opens and sounds as it did.
inline bool is_retired_plugin(const api::PluginInfo& p) {
    for (const char* id : {"urn:sonora:native:finisher", "urn:sonora:native:finisher-mono",
                           "urn:sonora:native:finisher_track", "urn:sonora:native:finisher_track-mono"}) {
        if (p.id == id) return true;
    }
    if (p.format != api::PluginFormat::Vst3 || p.vendor != "Sonora") return false;
    for (const char* name : {"AS Finisher", "AS Finisher (mono)", "AS Track Finisher", "AS Track Finisher (mono)"}) {
        if (p.name == name) return true;
    }
    return false;
}

// The replacement is in this catalog and runs. AS Tonal Trim is not installed
// by the packages until it holds its CPU class (ADR-0011 3.5): without it the
// finishers stay listed, so that no install offers neither.
inline bool replacement_offered(const std::vector<api::PluginInfo>& plugins) {
    for (const api::PluginInfo& p : plugins) {
        if (!p.usable) continue;
        if (p.id == "urn:sonora:native:tonaltrim") return true;
        if (p.format == api::PluginFormat::Vst3 && p.vendor == "Sonora" && p.name == "AS Tonal Trim") return true;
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
// the place of, and that one is there to use: the finishers (above), AS Vocal
// Balance, by AS Resonance (ADR-0397), and AS Cab, by AS Amp with Head off
// (owner, 2026-12-29). Without it the old one is offered as before.
inline std::vector<bool> replaced_plugins(const std::vector<api::PluginInfo>& plugins) {
    std::vector<bool> replaced(plugins.size(), false);
    const auto stands_in = [&](const api::PluginInfo& old, const char* native, const char* name) {
        for (const api::PluginInfo& p : plugins) {
            if (p.usable && p.inputs == old.inputs && p.outputs == old.outputs && is_native_plugin(p, native, name))
                return true;
        }
        return false;
    };
    const bool finishers = replacement_offered(plugins);
    for (std::size_t i = 0; i < plugins.size(); ++i) {
        const api::PluginInfo& p = plugins[i];
        replaced[i] = (finishers && is_retired_plugin(p)) ||
                      (is_native_plugin(p, "vocal_balance", "AS Vocal Balance") &&
                       stands_in(p, "resonance", "AS Resonance")) ||
                      (is_native_plugin(p, "cab", "AS Cab") && stands_in(p, "amp", "AS Amp"));
    }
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
