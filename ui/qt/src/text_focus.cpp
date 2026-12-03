// SPDX-License-Identifier: GPL-3.0-or-later
#include "text_focus.h"

#include <QQuickItem>
#include <QQuickWindow>
#include <QVariant>

namespace sonora::ui {

bool is_text_field(const QQuickItem* item) {
    if (item == nullptr || !item->isVisible() || !item->isEnabled()) return false;
    if (!item->inherits("QQuickTextInput") && !item->inherits("QQuickTextEdit")) return false;
    // A read-only field only shows text; the keys stay the profile's.
    return !item->property("readOnly").toBool();
}

bool typing_in(const QQuickWindow* window) {
    return window != nullptr && is_text_field(window->activeFocusItem());
}

}  // namespace sonora::ui
