// SPDX-License-Identifier: GPL-3.0-or-later
//
// The wiring of what SessionModel refuses a track command on: which engine
// tracks are armed, and the engine's track capacity (ADR-0271). The capacity,
// never ShellModel::trackCount(), which is the number of capture inputs: with
// that, an 8-input interface refused a ninth track. main() calls it once.
#pragma once

namespace sonora::ui {

class EngineAdapter;
class SessionModel;
class ShellModel;

void link_engine_tracks(const ShellModel& shell, SessionModel& session, const EngineAdapter& engine);

}  // namespace sonora::ui
