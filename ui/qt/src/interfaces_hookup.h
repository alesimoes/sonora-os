// SPDX-License-Identifier: GPL-3.0-or-later
//
// Connects the Interfaces model (ADR-0289) to the engine link, the session
// and the shell's held notices; main.cpp only calls this once.
#pragma once

#include <functional>

#include <QString>

#include "interfaces_model.h"

namespace sonora::ui {

class ControlAdapter;
class SessionModel;
class ShellModel;

// What Stop on the missing-interface dialog does, apart from the Qt objects
// so a test can drive it: go back to the session shown before the open, or,
// when there was none to go back to, say so as a held notice.
struct OpenCancel {
    std::function<QString()> previous_file;
    std::function<bool(const QString& file)> reopen;
    std::function<void(const QString& notice)> hold;
    void operator()(const QString& why) const;
};

void wire_interfaces(InterfacesModel& model, ControlAdapter& engine, SessionModel& session,
                     ShellModel& shell);

}  // namespace sonora::ui
