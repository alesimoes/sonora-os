// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine_tracks_link.h"

#include <vector>

#include "engine_adapter.h"
#include "session_model.h"
#include "shell_model.h"

namespace sonora::ui {

void link_engine_tracks(const ShellModel& shell, SessionModel& session, const EngineAdapter& engine) {
    session.setEngineTracks(
        [&shell]() {
            const QList<bool> armed = shell.armed();
            return std::vector<bool>(armed.begin(), armed.end());
        },
        // info() is read at each call: a reconnected engine may have another
        // capacity. 0 is "no limit known".
        [&shell, &engine]() {
            return shell.engineAlive() ? static_cast<int>(engine.info().track_count) : 0;
        });
}

}  // namespace sonora::ui
