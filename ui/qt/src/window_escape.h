// SPDX-License-Identifier: GPL-3.0-or-later
//
// Escape on the shell's windows: the key system eats the key before QML, so
// it asks the root item to close whatever window of its own is on top.
#pragma once

#include <QMetaObject>
#include <QObject>
#include <QVariant>

namespace sonora::ui {

// False: the root has no such window open (or no dismissWindow at all).
inline bool dismiss_window(QObject* root) {
    QVariant done;
    return root != nullptr && QMetaObject::invokeMethod(root, "dismissWindow", Q_RETURN_ARG(QVariant, done)) &&
           done.toBool();
}

}  // namespace sonora::ui
