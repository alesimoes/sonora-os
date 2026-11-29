// SPDX-License-Identifier: GPL-3.0-or-later
//
// What --demo adds to the session the interface opens (out of main.cpp):
// aux buses and sends, inserts, the cabinet a scene asks for, a tempo map.
// Each edits the snapshot through the model's own operations, so the demo
// is a session the model accepts, and says on stderr what it refused.
#pragma once

#include "sonora/api/messages.h"
#include "sonora/model/model.h"

namespace sonora::ui {

void add_demo_sends(model::Snapshot& s);
// The cabinet as the plugin host describes it, for the fake engine's catalog.
api::PluginInfo demo_cabinet_info();
void add_demo_cabinet(model::Snapshot& s);
// The id of the insert a scene makes crash, or 0.
model::Id add_demo_inserts(model::Snapshot& s);
void add_demo_tempo_map(model::Snapshot& s);

}  // namespace sonora::ui
