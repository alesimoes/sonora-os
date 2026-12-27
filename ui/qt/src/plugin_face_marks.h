// SPDX-License-Identifier: GPL-3.0-or-later
//
// The scale printed round a big knob whose table writes none
// (plugin_face_racks.cpp): the parameter's own values at even steps of the
// knob's travel, so a logarithmic attack reads 0.05 to 300 ms and not 0 to 10.
#pragma once

#include <string>
#include <vector>

#include "sonora/api/messages.h"

namespace sonora::ui {

// Five marks, least first, over the whole travel; empty when the plug-in has no
// such parameter or its range is not finite.
std::vector<std::string> face_marks(const api::PluginInfo& plugin, const std::string& key);

// One value as a scale prints it: two or three figures, "k" from a thousand up.
std::string face_mark(float value);

}  // namespace sonora::ui
