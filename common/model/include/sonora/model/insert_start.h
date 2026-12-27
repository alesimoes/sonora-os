// SPDX-License-Identifier: GPL-3.0-or-later
//
// The values a new insert starts with, when they are not the plug-in's own
// defaults.
//
// A session stores only the parameters somebody moved: a key it does not name
// stands at the plug-in's port default (engine/control plugin_hosting). So a
// port default can never be improved: every saved session with that knob
// untouched would change its sound. A better start is written here instead, as
// ordinary values of the insert that the operator adds: old sessions keep
// theirs, the new one carries its own and shows them on the panel.
//
// Only the native processors' LV2 plug-ins are listed: a VST3 insert stores
// normalised values by number, and starts at the plug-in's defaults.
#pragma once

#include <vector>

#include "sonora/model/operations.h"

namespace sonora::model {

// Plain values by LV2 symbol; empty for a plug-in that starts at its defaults.
std::vector<ParamValue> insert_start_params(const PluginRef& plugin);

// What a new insert of `plugin` carries: its start, and the session key for a
// tuner (key_follow.h). The one call the interface makes.
std::vector<ParamValue> new_insert_params(const PluginRef& plugin, const SessionKey& key);

}  // namespace sonora::model
