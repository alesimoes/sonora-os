// SPDX-License-Identifier: GPL-3.0-or-later
//
// The pieces a fade gesture is planned from (edit_fade_plan.cpp), shared by
// the key commands and the Fades dialog. Internal to ui/qt/src.
#pragma once

#include <string>
#include <vector>

#include "edit_controller.h"

namespace sonora::ui {

// One thing the selection would fade, with the track it is on.
struct TrackFadeTarget {
    FadeTarget target;
    model::Id playlist = 0;
    std::string track;
};

// What a gesture would submit, built whole before any of it is.
struct FadePlan {
    std::vector<model::Member> members;
    std::string note;         // a crossfade shortened to its handles
    model::Frames from = 0, to = 0;   // the range to show afterwards
};

}  // namespace sonora::ui
