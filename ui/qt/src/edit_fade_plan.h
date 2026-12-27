// SPDX-License-Identifier: GPL-3.0-or-later
//
// The pieces a fade gesture is planned from (edit_fade_plan.cpp), shared by
// the key commands and the Fades dialog. Internal to ui/qt/src.
#pragma once

#include <string>
#include <utility>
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
    bool clips = false;       // whole clips faded: they stay selected
    int shortened = 0;        // clips too short for the length asked
    model::Frames from = 0, to = 0;   // the range to show afterwards
    // Crossfades this plan sets again (left, right): they are not in the way
    // of the ones planned beside them.
    std::vector<std::pair<model::Id, model::Id>> replacing;
};

// The crossfades the targets would set again, for FadePlan::replacing.
inline void note_replaced(const std::vector<TrackFadeTarget>& targets, FadePlan& plan) {
    for (const TrackFadeTarget& t : targets) {
        if (t.target.kind == FadeTarget::Kind::Crossfade && t.target.existing) {
            plan.replacing.emplace_back(t.target.left, t.target.right);
        }
    }
}

}  // namespace sonora::ui
