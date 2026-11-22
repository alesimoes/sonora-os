// SPDX-License-Identifier: GPL-3.0-or-later
//
// The update check wired into the app (ADR-0344): QSettings for the level,
// the gate read from the transport and the session, the threaded service
// with the build's keys and base URL, set as the root item's updateModel.
// The dev channel never checks (plan section 1: it shows the commit only).
#pragma once

#include <memory>

#include "sonora/update/apply.h"
#include "update_model.h"
#include "update_settings_qt.h"

class QQuickItem;

namespace sonora::ui {

class ShellModel;
class SessionModel;

// Busy unless the transport is stopped, the engine's frame is fresh and the
// session is saved; anything else it cannot read is Unknown (busy).
class ShellActivityGate final : public update::ActivityGate {
public:
    ShellActivityGate(const ShellModel& shell, const SessionModel& session) : shell_(shell), session_(session) {}
    update::Activity activity() const override;

private:
    const ShellModel& shell_;
    const SessionModel& session_;
};

class UpdateHost {
public:
    UpdateHost(QQuickItem* root, ShellModel& shell, SessionModel& session);
    ~UpdateHost();
    UpdateHost(const UpdateHost&) = delete;
    UpdateHost& operator=(const UpdateHost&) = delete;
    UpdateModel& model() { return *model_; }

private:
    QSettingsUpdateSettings settings_;
    ShellActivityGate gate_;
    std::unique_ptr<UpdateModel> model_;
};

}  // namespace sonora::ui
