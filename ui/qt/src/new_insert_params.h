// SPDX-License-Identifier: GPL-3.0-or-later
//
// The values a new insert starts with when they are not the plug-in's port
// defaults. A session stores only the values that were moved, and a value it
// lacks stays at the port default, so a processor whose sound improved keeps
// the old behaviour as its default and a new insert asks for the new one here
// (ADR-0388). Copies and re-opened sessions never pass through this.
#pragma once

#include <vector>

#include "sonora/api/messages.h"
#include "sonora/model/model.h"

namespace sonora::ui {

// `ref` is `plugin` as the document names it. The session key for a tuner
// (ADR-0294), the current law for AS Stereo Lock and AS Bass Mono, AS Reverb's
// early pattern, the de-esser and tube EQ (insert_start_values.h) and the
// processors the model lists (sonora/model/insert_start.h); empty for the rest,
// and for an installed version without the parameter.
std::vector<model::ParamValue> new_insert_params(const api::PluginInfo& plugin, const model::PluginRef& ref,
                                                 const model::SessionKey& key);

}  // namespace sonora::ui
