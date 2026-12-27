// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a new insert of one of our processors opens with when that is not the
// port default (ADR-0390). A session stores only the values that were moved,
// and one it lacks opens at the port default; so when a processor learns a
// better way to work, the default has to stay the old way or old mixes would
// change. The better way is written into the insert as it is made, where the
// session keeps it.
#pragma once

#include <vector>

#include "sonora/api/messages.h"
#include "sonora/model/model.h"

namespace sonora::ui {

// In the plug-in's own values, by the keys of its catalog entry; empty for a
// plug-in that opens at its defaults. A parameter the entry does not have (an
// older build of the plug-in) is left out.
std::vector<model::ParamValue> insert_start_values(const api::PluginInfo& plugin);

// Those, and what the model gives a new insert: the other processors' start
// values and the session's key for a tuner (model::new_insert_params).
std::vector<model::ParamValue> new_insert_params(const api::PluginInfo& plugin, const model::PluginRef& ref,
                                                 const model::SessionKey& key);

}  // namespace sonora::ui
