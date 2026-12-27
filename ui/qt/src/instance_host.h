// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a session handed over by a second launch does here (instance_link.h):
// the window comes forward and the session opens, as from File > Open. With
// unsaved edits it is only chosen in the Open panel, whose "Discard edits"
// is the operator's to press.
#pragma once

#include <QString>
#include <functional>

#include "instance_link.h"

class QQuickView;

namespace sonora::ui {

class SessionModel;

// `ask` shows the Open panel at a file. True when the session was asked of
// the engine, or is the one open.
bool open_handed_over(SessionModel& session, const QString& path, const std::function<void(const QString&)>& ask);

class InstanceHost {
public:
    // Listens beside `engine_socket`; empty: nothing to listen beside.
    InstanceHost(QQuickView& view, SessionModel& session, const QString& engine_socket);

private:
    InstanceServer server_;
};

}  // namespace sonora::ui
