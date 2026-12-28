// SPDX-License-Identifier: GPL-3.0-or-later
//
// One choice of a cabinet panel as a button, lit while it is the one held.
import QtQuick
import Sonora

Rectangle {
    id: push
    property string label
    property bool held: false
    signal picked(int modifiers)
    height: 28
    radius: 4
    color: held ? "#2f6fa8" : "#202226"
    border.color: activeFocus ? "#eef0f4" : "#4a4d55"
    activeFocusOnTab: true
    Accessible.role: Accessible.RadioButton
    Accessible.name: label
    Accessible.checked: held
    Accessible.onPressAction: picked(0)
    Keys.onSpacePressed: picked(0)
    Keys.onReturnPressed: picked(0)
    Text {
        anchors.centerIn: parent
        text: push.label
        color: "#eef0f4"
        font { family: Theme.fontFamily; pixelSize: 11 }
    }
    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        onClicked: (m) => push.picked(m.modifiers)
    }
}
