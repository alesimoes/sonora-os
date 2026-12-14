// SPDX-License-Identifier: GPL-3.0-or-later
//
// main()'s one line for the Note Pitch panel: the controller on the real
// session (its selected region, its folder) and the engine's Hello read,
// handed to the window as the `pitchPanel` property. Kept out of main.cpp so
// that file changes by one call.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "pitch_panel_controller.h"
#include "sonora/command.h"

namespace sonora::ui {

class EditController;
class EngineAdapter;
class SessionModel;
class ShellModel;

// `aim`, while not 0, is the region acted on instead of the selected one.
std::unique_ptr<PitchPanelController> make_pitch_panel(
    EditController& edit, EngineAdapter& engine, std::function<std::string()> folder,
    std::shared_ptr<const uint64_t> aim = nullptr);

// Sets the window's `pitchPanel` property; the caller keeps the result alive.
std::unique_ptr<PitchPanelController> attach_pitch_panel(QQuickItem* root, SessionModel& session,
                                                         ShellModel& shell,
                                                         CommandRegistry& local);

}  // namespace sonora::ui
