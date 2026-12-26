// SPDX-License-Identifier: GPL-3.0-or-later
//
// One single-choice setting of the Bounce window as a drop-down. `options` is a
// list of { value, label, name, available }; `name` is the row's objectName.
import QtQuick
import Sonora

ChoiceDropDown {
    id: choice
    required property var owner
    property var options: []
    property var value
    signal chosen(var value)

    width: parent.width
    popupParent: owner
    wheelSteps: false
    altResets: false
    opacity: enabled ? 1.0 : 0.45
    labels: options.map(o => o.label)
    itemNames: options.map(o => o.name)
    unavailable: options.map(o => o.available === false)
    current: options.findIndex(o => o.value === value)
    onPicked: (index) => chosen(options[index].value)
    // A list left open must not be there when the row or the window returns.
    onVisibleChanged: if (!visible) open = false
}
