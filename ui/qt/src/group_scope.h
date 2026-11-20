// SPDX-License-Identifier: GPL-3.0-or-later
//
// Who a mix gesture moves: the track under the hand and the group it is in
// (Linked, as ever), or the track alone while Ctrl+Shift is held (the group
// override chord). A plain enum so the controller needs no Qt for it.
#pragma once

#include <QtCore/qnamespace.h>

namespace sonora::ui {

enum class GroupScope { Linked, Alone };

// The pointer modifier that overrides the group: Control and Shift both held.
// Tested BEFORE the Ctrl-alone cases (solo safe, record safe, fine adjust) so
// the chord never also toggles them.
inline bool overrideGroup(int modifiers) {
    const int both = Qt::ControlModifier | Qt::ShiftModifier;
    return (modifiers & both) == both;
}

// The modifiers that say Alone again, for a latched scope handed on.
inline int scopeModifiers(GroupScope scope) {
    return scope == GroupScope::Alone ? (Qt::ControlModifier | Qt::ShiftModifier) : 0;
}

inline GroupScope scopeFor(int modifiers) {
    return overrideGroup(modifiers) ? GroupScope::Alone : GroupScope::Linked;
}

}  // namespace sonora::ui
