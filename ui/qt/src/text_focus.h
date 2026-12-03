// SPDX-License-Identifier: GPL-3.0-or-later
//
// Whether the keyboard is in a text field: the profile's keys then belong to
// the field. A field used to have to say so itself (ShellModel::setTextEntry)
// and fields that forgot (the mixer's bus name, among others) turned typed
// letters into commands.
#pragma once

class QQuickItem;
class QQuickWindow;

namespace sonora::ui {

// An editable, visible, enabled TextInput or TextEdit (Controls' TextField
// and TextArea are those).
bool is_text_field(const QQuickItem* item);

// The window's focused item is such a field.
bool typing_in(const QQuickWindow* window);

}  // namespace sonora::ui
