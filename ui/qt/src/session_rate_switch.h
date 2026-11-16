// SPDX-License-Identifier: GPL-3.0-or-later
//
// The wiring of a session at another sample rate (ADR-0270): SessionModel
// asks through the shell for engine.rate.switch, and hears the engine's
// refusal through the shell's reply hook. main() calls it once.
#pragma once

namespace sonora::ui {

class ShellModel;
class SessionModel;

void link_rate_switch(ShellModel& shell, SessionModel& session);

}  // namespace sonora::ui
