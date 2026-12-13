// SPDX-License-Identifier: GPL-3.0-or-later
//
// Ties the track views and the session both ways, for main() and the tests
// that load Main.qml: a view changed lays the Edit rows out again, and a
// session changed (opened, or its tracks moved) is announced to whatever
// reads the views' rows: the Mix strips, the Groups list, the Tracks list.
#pragma once

#include <QObject>

#include "session_model.h"
#include "track_view_model.h"

namespace sonora::ui {

inline void follow_session(TrackViewModel& views, SessionModel& session) {
    QObject::connect(&views, &TrackViewModel::changed, &session, &SessionModel::documentUpdated);
    // Queued: contentChanged is emitted from inside the session's own sync,
    // which changed() above would enter again.
    QObject::connect(&session, &SessionModel::contentChanged, &views, &TrackViewModel::sync,
                     Qt::QueuedConnection);
}

}  // namespace sonora::ui
