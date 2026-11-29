// SPDX-License-Identifier: GPL-3.0-or-later
//
// The TrackViewModel the way main.cpp wires it, over an in-memory store, for
// the tests that load Main.qml: the Edit rows and the Mix strips both read it
// (ADR-0297), so a window loaded without it shows every track and hides none.
#pragma once

#include <QObject>
#include <QQmlContext>
#include <QQuickView>
#include <string>

#include "edit_controller.h"
#include "session_model.h"
#include "shell_model.h"
#include "track_view_model.h"
#include "track_views.h"

namespace sonora::ui::test {

struct TrackViewsWiring {
    FakeTrackViewStore store;
    TrackViewModel model;

    TrackViewsWiring(SessionModel& session, ShellModel& shell)
        : model(store,
                {[&session]() { return session.controller().snapshot().settings.session_id; },
                 [&session]() {
                     return static_cast<int>(session.controller().snapshot().edit->tracks.size());
                 },
                 [&session](int i) -> std::uint64_t {
                     const auto& ts = session.controller().snapshot().edit->tracks;
                     return i >= 0 && static_cast<std::size_t>(i) < ts.size()
                                ? ts[static_cast<std::size_t>(i)]->id : 0;
                 },
                 [&session](int i) -> std::string {
                     const auto& ts = session.controller().snapshot().edit->tracks;
                     return i >= 0 && static_cast<std::size_t>(i) < ts.size()
                                ? ts[static_cast<std::size_t>(i)]->name : std::string();
                 },
                 [&shell](int i) {
                     const QList<bool> armed = shell.armed();
                     return shell.engineAlive() && i >= 0 && i < armed.size() && armed[i];
                 },
                 [&session]() { return session.controller().selected_tracks(); },
                 [&session]() { return session.controller().view().track_height; },
                 [&session]() { return session.controller().view().height; },
                 [&session](int row) { session.controller().scroll_to_row(row); }}) {
        session.controller().set_row_policy(&model);
        QObject::connect(&model, &TrackViewModel::changed, &session,
                         &SessionModel::documentUpdated);
    }

    // Before setSource: the QML reads it as `trackViews`.
    void expose(QQuickView& view) {
        view.rootContext()->setContextProperty(QStringLiteral("trackViews"), &model);
    }
};

}  // namespace sonora::ui::test
