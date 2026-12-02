// SPDX-License-Identifier: GPL-3.0-or-later
//
// A small two-state button of the AS-2A service strip (stereo link, external
// key): the name, and a lamp that says whether it is in. Bound to a two-step
// parameter (step 1 is in). Click, Space or Enter flip it, Alt-click is the
// default; the state is also in the accessibility text.
import QtQuick
import Sonora

Item {
    id: pl
    required property FaceBridge face
    property string param: ""
    property string label: ""
    property color ink: "#24262a"
    readonly property bool on: face.now(param).step === 1

    objectName: "as2aPill_" + param
    width: 84; height: 22
    enabled: face.has(param)
    opacity: enabled ? 1 : 0.45
    activeFocusOnTab: true
    Accessible.role: Accessible.CheckBox
    Accessible.name: label
    Accessible.description: label + ", " + face.now(param).text
    Accessible.checked: on
    Accessible.onToggleAction: pl.flip()
    function flip() { face.pick(param, on ? 0 : 1) }

    Rectangle {
        anchors.fill: parent; radius: 3
        color: area.containsMouse ? "#e4e6e8" : "#d4d6d8"
        border.color: pl.activeFocus ? Theme.accent : "#8d9093"
        border.width: pl.activeFocus ? 2 : 1
    }
    Rectangle {
        x: 7; y: 7; width: 8; height: 8; radius: 4
        color: pl.on ? "#ff3b2a" : "#5a1512"
        border.color: "#50000000"
    }
    Text {
        x: 21; anchors.verticalCenter: parent.verticalCenter
        text: pl.label
        color: pl.ink
        font { family: Theme.fontFamily; pixelSize: 8; letterSpacing: 1.2 }
    }
    MouseArea {
        id: area
        objectName: "as2aPillArea_" + pl.param
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: (m) => {
            if (m.modifiers & Qt.AltModifier) pl.face.reset(pl.param)
            else pl.flip()
        }
    }
    Keys.onPressed: (e) => {
        if (e.key === Qt.Key_Space || e.key === Qt.Key_Return || e.key === Qt.Key_Enter) {
            pl.flip()
            e.accepted = true
        }
    }
}
