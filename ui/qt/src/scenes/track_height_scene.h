// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the track height scenes share (ADR-0106): the Edit window with every
// track at one named height, set through the command a key sends
// (track.height on each track). The header adapts to the height: at mini
// only the name and R I S M, at extreme the fader as well.
#pragma once

#include <cstdio>

#include "screenshot_scene.h"

namespace sonora::ui {

inline ShotScene track_height_scene(const char* height) {
    ShotScene s;
    s.name = QStringLiteral("edit-height-") + QString::fromLatin1(height);
    s.take = false;
    const QString preset = QString::fromLatin1(height);
    s.apply = [preset](ShotContext& c) {
        when_open(c, [preset](ShotContext& open) {
            for (int i = 0; i < open.session.trackCount(); ++i) {
                if (open.model.invokeWith(QStringLiteral("track.height"), i, preset)) continue;
                std::fprintf(stderr, "sonora-ui: track.height: %s\n", qPrintable(open.model.statusText()));
                return;
            }
        });
    };
    return s;
}

}  // namespace sonora::ui
