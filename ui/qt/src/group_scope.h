// SPDX-License-Identifier: GPL-3.0-or-later
//
// Who a mix gesture moves: the track under the hand and the group it is in
// (Linked, as ever), or the track alone (the group override, Ctrl+Shift in
// the interface, group_modifier.h). Qt-free: the controller takes it.
#pragma once

namespace sonora::ui {

enum class GroupScope { Linked, Alone };

}  // namespace sonora::ui
