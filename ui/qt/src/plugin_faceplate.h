// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which hardware-style faceplate the insert panel draws for a plug-in
// (docs/images/plugins/mockups): one of our own native processors whose
// panel was designed, and only when the catalog entry has every parameter
// that panel puts under the hand. Anything else gets the generic panel: a
// faceplate with a knob that moves nothing would be a control that lies.
//
// The names are ours (SN-Lume, SN-Talon, SN-Aurea); no brand or model.
#pragma once

#include <string>
#include <vector>

#include "sonora/api/messages.h"

namespace sonora::ui {

struct Faceplate {
    const char* kind;      // what InsertModel::panelFaceplate says: "lume", "talon", "aurea"
    const char* native;    // the processor's directory under plugins/native
    const char* name;      // its catalog name, for a format whose id is not the URI
    const char* product;   // the name printed on the panel
    std::vector<std::string> required;  // PluginParam::key of every control on it
};

// Every faceplate there is, in a fixed order.
const std::vector<Faceplate>& faceplates();

// The faceplate of `p`, or nullptr: not one of ours, or a parameter the
// panel needs is not in the entry.
const Faceplate* faceplate_for(const api::PluginInfo& p);

}  // namespace sonora::ui
