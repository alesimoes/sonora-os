// SPDX-License-Identifier: GPL-3.0-or-later
#include "interfaces_hookup.h"

#include <algorithm>
#include <string>

#include "control_adapter.h"
#include "model_access.h"
#include "session_model.h"
#include "shell_model.h"

namespace sonora::ui {

void OpenCancel::operator()(const QString& why) const {
    const QString prev = previous_file ? previous_file() : QString();
    if (!prev.isEmpty() && reopen && reopen(prev)) return;
    if (hold) {
        hold(QStringLiteral("The session was not kept: ") + why +
             (prev.isEmpty() ? QStringLiteral(" There was no saved session to go back to; open or create one.")
                             : QStringLiteral(" ") + prev + QStringLiteral(" could not be opened again.")));
    }
}

void wire_interfaces(InterfacesModel& model, ControlAdapter& engine, SessionModel& session,
                     ShellModel& shell) {
    model.set_link(
        [&engine](const std::string& command, const std::string& argument) {
            CommandContext ctx;
            ctx.argument = argument;
            return engine.send(command, ctx);
        },
        [&engine]() {
            const auto& caps = engine.info().capabilities;
            return std::find(caps.begin(), caps.end(), api::kCapabilityDeviceSet) != caps.end();
        },
        [&engine]() { return engine.info().sample_rate; },
        [&session](uint64_t id) {
            const auto* t = find_track(session.controller().snapshot(), static_cast<model::Id>(id));
            return t != nullptr ? QString::fromStdString(t->name) : QString();
        });
    engine.setInterfacesSink([&model](const api::EngineEvent& e) {
        api::DeviceSetReport report;
        std::string why;
        if (api::decode_device_set(e.text, report, why)) model.on_report(report);
    });
    QObject::connect(&session, &SessionModel::sessionOpened, &model, &InterfacesModel::on_session_opened);
    OpenCancel cancel;
    cancel.previous_file = [&session]() { return session.fileBeforeOpen(); };
    cancel.reopen = [&session](const QString& f) { return session.openSession(f, true); };
    cancel.hold = [&shell](const QString& n) { shell.addNotice(n); };
    QObject::connect(&model, &InterfacesModel::openCancelled, &model, cancel);
}

}  // namespace sonora::ui
