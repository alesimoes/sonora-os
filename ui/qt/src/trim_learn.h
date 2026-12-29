// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Learn / Analyze button of a trim faceplate: what it says and what a
// press writes. A plug-in that has it declares the count parameter
// "match_take" (with "match_lock") or "hold"; while it measures, its trim
// meter reads -1 .. -2 for how far it is.
#pragma once

#include <QVariantMap>

#include <string>
#include <utility>
#include <vector>

#include "trim_view.h"

namespace sonora::ui {

// {visible: false} without the count parameter, else {visible, label, held,
// busy, text}. `rms` is the trim meter's value, null without a current frame.
QVariantMap trim_learn_view(const api::PluginInfo& plugin, const TrimValueOf& value_of, const double* rms);

// The parameters a press writes, in order, as {key, value}. `file_loaded`: a
// reference is loaded, so it is put in use. `off`: back to following.
std::vector<std::pair<std::string, float>> trim_learn_writes(const api::PluginInfo& plugin, const TrimValueOf& value_of,
                                                             bool file_loaded, bool off);

}  // namespace sonora::ui
