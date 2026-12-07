// SPDX-License-Identifier: GPL-3.0-or-later
//
// Wires ADR-0358's two models to the shell's engine link and reply stream,
// installs session.remove_unused_audio and window.session_trash, and hands
// the models to Main.qml. The hooks go when the host does.
#pragma once

#include <memory>

#include "key_router.h"
#include "session_trash_model.h"
#include "unused_media_model.h"

class QQuickItem;

namespace sonora::ui {

class SessionModel;
class ShellModel;

class UnusedMediaHost {
public:
    UnusedMediaHost(QQuickItem* root, ShellModel& shell, SessionModel& session,
                    CommandRegistry& local);
    ~UnusedMediaHost();
    UnusedMediaHost(const UnusedMediaHost&) = delete;
    UnusedMediaHost& operator=(const UnusedMediaHost&) = delete;

    UnusedMediaModel& media() { return *media_; }
    SessionTrashModel& trash() { return *trash_; }

private:
    ShellModel& shell_;
    std::unique_ptr<UnusedMediaModel> media_;
    std::unique_ptr<SessionTrashModel> trash_;
};

}  // namespace sonora::ui
