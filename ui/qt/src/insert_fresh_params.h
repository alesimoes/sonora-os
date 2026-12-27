// SPDX-License-Identifier: GPL-3.0-or-later
//
// The values a new insert of our own effects starts with where they differ
// from the plug-in's defaults. AS Reverb's Space, AS Echo's Character and AS
// Chorus's Voicing default to the sound older sessions were mixed with,
// because a session stores an insert's values by key and a key it lacks plays
// the default (ADR-0356 section 11). A new insert has no such past, so it
// gets the newer algorithm written into it when it is placed.
#pragma once

#include <vector>

#include "sonora/api/messages.h"
#include "sonora/model/operations.h"

namespace sonora::ui {

// Empty for any other plug-in, for the VST3 builds, and for an installed
// version that does not have the parameter.
std::vector<model::ParamValue> fresh_insert_params(const api::PluginInfo& plugin);

}  // namespace sonora::ui
