// SPDX-License-Identifier: GPL-3.0-or-later
//
// The insert chooser's two pure rules (ADR-0249): which group heading a
// plugin sits under, from the classes it declares, and whether it fits a
// track's width. Both are functions of the catalog entry alone, so the list,
// the sidebar and the refusal text cannot disagree.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sonora/api/messages.h"

namespace sonora::ui {

// The headings, in the order the chooser shows them; Other is last.
const std::vector<std::string>& plugin_group_names();

// The heading for `p`: the first of its categories (any case) the table
// knows wins; VST3's catch-all "Fx" is skipped; none known is "Other".
std::string group_of(const api::PluginInfo& p);

// True when the scan accepted `p` and it runs `channels` in and out, or a
// mono track takes it as the insert that makes it stereo (ADR-0367; the
// engine refuses a second one). InsertController::refusal explains its
// negation.
bool fits(const api::PluginInfo& p, uint32_t channels);

// "mono", "stereo", "6-channel".
std::string channels_word(uint32_t channels);

}  // namespace sonora::ui
