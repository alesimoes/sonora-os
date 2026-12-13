// SPDX-License-Identifier: GPL-3.0-or-later
//
// Ties the track views to the session and the shell, for main() and the tests
// that load Main.qml: a view changed lays the Edit rows out again, and what
// changes the rows from outside (a session opened, tracks moved, armed or
// disarmed, the engine gone) is announced to whatever reads them: the Mix
// strips, the Groups list, the Tracks list.
#pragma once

#include <QObject>

#include "session_model.h"
#include "shell_model.h"
#include "track_view_model.h"

namespace sonora::ui {

inline void follow_session(TrackViewModel& views, SessionModel& session, ShellModel& shell) {
    QObject::connect(&views, &TrackViewModel::changed, &session, &SessionModel::documentUpdated);
    // Queued: contentChanged is emitted from inside the session's own sync,
    // which changed() above would enter again.
    QObject::connect(&session, &SessionModel::contentChanged, &views, &TrackViewModel::sync,
                     Qt::QueuedConnection);
    QObject::connect(&shell, &ShellModel::tracksChanged, &views, &TrackViewModel::sync,
                     Qt::QueuedConnection);
    QObject::connect(&shell, &ShellModel::engineAliveChanged, &views, &TrackViewModel::sync,
                     Qt::QueuedConnection);
}

}  // namespace sonora::ui
