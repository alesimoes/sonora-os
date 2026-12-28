// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Drum Kit Maker in the running application (ADR-0400): the controller on
// the engine's preview voice and plugin.file.set, the insert panel's strips
// and the analyser process. Call it after attach_loop_browser and
// wire_tone_slots: their reply hooks are chained, not replaced.
#pragma once

#include <memory>

#include "drum_kit_controller.h"

class QQmlContext;
class QQuickItem;

namespace sonora::ui {

class ControlAdapter;
class InsertModel;
class SessionModel;
class ShellModel;

// Also published to QML as the context property "drumKits", for the plug-in's
// faceplate.
std::unique_ptr<DrumKitController> wire_drum_kit(QQuickItem* root, QQmlContext* context, ControlAdapter& engine,
                                                 ShellModel& model, SessionModel& session, InsertModel& inserts);

}  // namespace sonora::ui
