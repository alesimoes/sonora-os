// SPDX-License-Identifier: GPL-3.0-or-later
//
// What automation_edit.cpp and automation_follow.cpp share. Internal to them.
#pragma once

#include <vector>

#include "automation_edit.h"

namespace sonora::ui::automation_detail {

using namespace model;

// True when `i` is one of a step's two points.
inline bool has_partner(const std::vector<AutomationPoint>& pts, std::size_t i) {
    return (i > 0 && pts[i - 1].at == pts[i].at) ||
           (i + 1 < pts.size() && pts[i + 1].at == pts[i].at);
}

// The lane an edit replaces points of: its param, a plugin lane's insert and
// key, a send lane's send, without which apply() would look for another lane.
inline void aim(EditAutomation& op, const AutomationLane& lane) {
    op.param = lane.param;
    op.insert = lane.insert;
    op.key = lane.key;
    op.send = lane.send;
}

}  // namespace sonora::ui::automation_detail
