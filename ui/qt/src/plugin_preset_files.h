// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where the native plug-ins' presets are for the application (ADR-0393): the
// factory files compiled in as resources (plugins/native/<name>/presets.json)
// and the user's folder.
#pragma once

#include <string>

namespace sonora::ui {

// ParamPresetLibrary::FactorySource over the resources.
bool factory_param_presets(const std::string& native, std::string& bytes);

// <data dir>/plugin-presets; "" when no data dir is known. Not "presets",
// which is the engine's store for whole plug-in states (ADR-0029).
std::string user_param_preset_root();

}  // namespace sonora::ui
