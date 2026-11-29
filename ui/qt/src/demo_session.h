// SPDX-License-Identifier: GPL-3.0-or-later
//
// What --demo adds to the session the interface opens (out of main.cpp):
// aux buses and sends, inserts, the cabinet a scene asks for, a tempo map.
// Each edits the snapshot through the model's own operations, so the demo
// is a session the model accepts, and says on stderr what it refused.
#pragma once

#include <QGuiApplication>

#include "app_options.h"
#include "scenes/screenshot_scene.h"
#include "sonora/api/fake_engine.h"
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

// Once the windows are up under --demo: the first tracks armed, a take
// rolling unless the scene or --open says no, and, a moment later, the whole
// session in view with the snare's second region selected and the scene's
// own hooks run. `fake` and `demo_crash` are the fake engine's and the
// insert a scene makes crash on it (null and 0 on a real engine).
void start_demo(QGuiApplication& app, const Options& opt, ShotContext scene, api::testing::FakeEngine* fake,
                model::Id demo_crash);

}  // namespace sonora::ui
