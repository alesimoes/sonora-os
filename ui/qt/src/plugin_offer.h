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

// `replaced`: replacement_offered() of the catalog p is from.
inline bool is_never_offered(const api::PluginInfo& p, bool replaced) {
    return is_example_plugin(p) || (replaced && is_retired_plugin(p));
}

// withheld[i] is true when plugins[i] is never offered: an example, a retired
// plug-in whose replacement is here, or the twin in the other format of a plug-in already offered.
inline std::vector<bool> withheld_plugins(const std::vector<api::PluginInfo>& plugins) {
    std::vector<bool> withheld = format_twin_yields(plugins);
    const bool replaced = replacement_offered(plugins);
    for (std::size_t i = 0; i < plugins.size(); ++i) {
        if (is_never_offered(plugins[i], replaced)) withheld[i] = true;
    }
    return withheld;
}

}  // namespace sonora::ui
