// SPDX-License-Identifier: GPL-3.0-or-later
//
// Plug-in values that are for the ears of whoever turns them, not part of the
// mix: the AS EQ's band Listen (ADR-0396 section 4). They live in the document
// like any value, so every window shows them and the host gets them, but no
// session file, autosave or template holds them (session_file_write.cpp).
#pragma once

#include <string_view>

#include "sonora/model/model.h"

namespace sonora::model {

// `key` in the plug-in's format-native form: an LV2 symbol, or a VST3 ParamID
// in decimal (ADR-0012 section 5.2).
bool is_audition_param(const PluginRef& plugin, std::string_view key);

}  // namespace sonora::model
