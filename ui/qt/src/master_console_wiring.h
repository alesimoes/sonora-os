// SPDX-License-Identifier: GPL-3.0-or-later
//
// Connects the Master button of AS Mastering (master_console_controller.h) to
// the engine link, the session and the insert chains, and publishes it to QML
// as the context property "masterConsole". main.cpp calls this once, after
// whatever else hooks the plugin.file replies: a reply that is not the
// console's goes on to the hook that was there.
#pragma once

#include <functional>
#include <memory>
#include <string>

#include "master_console_controller.h"

class QQmlContext;

namespace sonora::ui {

class ControlAdapter;
class InsertModel;
class SessionModel;
class ShellModel;

std::unique_ptr<MasterConsoleController> wire_master_console(
    ControlAdapter& engine, ShellModel& shell, SessionModel& session, InsertModel& inserts, QQmlContext* context,
    std::function<std::unique_ptr<ui_mix_balance::TrackRenderer>(std::string& why)> make_render);

}  // namespace sonora::ui
