// SPDX-License-Identifier: GPL-3.0-or-later
#include "master_console_wiring.h"

#include <QQmlContext>
#include <algorithm>
#include <utility>

#include "control_adapter.h"
#include "insert_model.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/plugin_files.h"

namespace sonora::ui {

std::unique_ptr<MasterConsoleController> wire_master_console(
    ControlAdapter& engine, ShellModel& shell, SessionModel& session, InsertModel& inserts, QQmlContext* context,
    std::function<std::unique_ptr<ui_mix_balance::TrackRenderer>(std::string& why)> make_render) {
    MasterConsoleController::Hooks hooks;
    hooks.make_render = std::move(make_render);
    hooks.make_runner = [](std::string& why) { return make_master_console_runner({}, why); };
    hooks.session_folder = [&session] { return session.engineFolder().toStdString(); };
    hooks.files.available = [&engine] {
        const auto& caps = engine.info().capabilities;
        return std::find(caps.begin(), caps.end(), api::kCapabilityPluginFiles) != caps.end();
    };
    hooks.files.send = [&engine](const std::string& command, const std::string& argument) {
        CommandContext ctx;
        ctx.argument = argument;
        return engine.send(command, ctx);
    };
    hooks.files.hold = [&session](const std::string& text) {
        emit session.heldNotice(QString::fromStdString(text));
    };
    auto controller = std::make_unique<MasterConsoleController>(inserts.controller(), std::move(hooks));
    MasterConsoleController* const c = controller.get();
    QObject::connect(&session, &SessionModel::sessionOpened, c, &MasterConsoleController::sessionOpened);
    QObject::connect(&inserts, &InsertModel::changed, c, &MasterConsoleController::documentChanged);
    context->setContextProperty(QStringLiteral("masterConsole"), c);
    for (const char* command : {api::kCommandPluginFileGet, api::kCommandPluginFileSet}) {
        auto previous = shell.replyHook(command);
        shell.setReplyHook(command, [previous, c](const CommandOutcome& r) {
            if (c->onFileReply(r.seq, r.result == DispatchResult::Ok, r.message)) return;
            if (previous) previous(r);
        });
    }
    return controller;
}

}  // namespace sonora::ui
