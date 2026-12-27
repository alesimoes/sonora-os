// SPDX-License-Identifier: GPL-3.0-or-later
//
// Keeps the strips' held peaks on the strips they were read on. The peaks are
// read by the engine's index and the document says which strip that is, so a
// track moved, added in the middle or removed clears the places that now show
// another strip, and a session just opened clears them all.
#pragma once

#include <QObject>
#include <cstddef>
#include <memory>
#include <vector>

#include "session_model.h"
#include "shell_model.h"
#include "strip_peaks.h"

namespace sonora::ui {

inline void follow_strip_peaks(SessionModel& session, ShellModel& shell) {
    struct Places {
        std::vector<model::Id> tracks;
        std::vector<model::Id> buses;
    };
    auto shown = std::make_shared<Places>();
    StripPeaks* peaks = shell.stripPeaks();
    const auto follow = [&session, peaks, shown]() {
        const model::EditState& e = *session.controller().snapshot().edit;
        Places now;
        for (const auto& t : e.tracks) now.tracks.push_back(t->id);
        for (const model::Bus& b : e.buses) now.buses.push_back(b.id);
        peaks->resize(now.tracks.size(), now.buses.size());
        const auto clear_moved = [peaks](const std::vector<model::Id>& was,
                                         const std::vector<model::Id>& is, int kind) {
            for (std::size_t i = 0; i < is.size() && i < was.size(); ++i) {
                if (was[i] != is[i]) peaks->clear(kind, static_cast<int>(i));
            }
        };
        clear_moved(shown->tracks, now.tracks, StripPeaks::Track);
        clear_moved(shown->buses, now.buses, StripPeaks::Aux);
        *shown = std::move(now);
    };
    QObject::connect(&session, &SessionModel::contentChanged, peaks, follow);
    QObject::connect(&session, &SessionModel::sessionOpened, peaks, &StripPeaks::clearAll);
    follow();
}

}  // namespace sonora::ui
