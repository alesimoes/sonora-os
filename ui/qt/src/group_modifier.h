// SPDX-License-Identifier: GPL-3.0-or-later
//
// The pointer modifier that selects a GroupScope: Ctrl+Shift is Alone.
#pragma once

#include <QtCore/qnamespace.h>

#include "group_scope.h"

namespace sonora::ui {

// Control and Shift both held. Tested BEFORE the Ctrl-alone cases (solo safe,
// record safe, fine adjust) so the chord never also toggles them.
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
