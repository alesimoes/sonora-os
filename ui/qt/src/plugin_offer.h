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

// withheld[i] is true when plugins[i] is never offered: an example, or the
// twin in the other format of a plug-in already offered.
inline std::vector<bool> withheld_plugins(const std::vector<api::PluginInfo>& plugins) {
    std::vector<bool> withheld = format_twin_yields(plugins);
    for (std::size_t i = 0; i < plugins.size(); ++i) {
        if (is_example_plugin(plugins[i])) withheld[i] = true;
    }
    return withheld;
}

}  // namespace sonora::ui
