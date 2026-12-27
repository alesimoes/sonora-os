// SPDX-License-Identifier: GPL-3.0-or-later
//
// A choice of the AS Mastering faceplate: the position in words, with an arrow
// each side that steps to the one before or after. A click on the words steps
// on and comes round. Alt-click is the default.
import QtQuick
import Sonora

Rectangle {
    id: pickr
    required property FaceBridge face
    property string param
    readonly property int count: face.spec(param).labels.length
    readonly property int step: Math.max(0, face.now(param).step)
    function go(to, alt) {
        if (alt) face.reset(param)
        else if (to >= 0 && to < count && to !== step) face.pick(param, to)
    }

    objectName: "m2Choice_" + param
    width: 71; height: 20; radius: 3
    visible: face.has(param)
    color: "#15181c"
    border.color: activeFocus ? "#ffffff" : "#3b424a"
    activeFocusOnTab: true
    Keys.onLeftPressed: go(step - 1, false)
    Keys.onRightPressed: go(step + 1, false)
    Accessible.role: Accessible.ComboBox
    Accessible.name: face.spec(param).name
    Accessible.description: face.now(param).text

    Repeater {
        model: 2
        Text {
            required property int index
            x: index === 0 ? 0 : pickr.width - width
            width: 12; height: pickr.height
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            text: index === 0 ? "\u2039" : "\u203a"
            color: "#d9a441"
            opacity: (index === 0 ? pickr.step > 0 : pickr.step < pickr.count - 1) ? 1 : 0.25
            font { family: Theme.fontFamily; pixelSize: 13; weight: Font.Bold }
        }
    }
    Text {
        objectName: "m2ChoiceText_" + pickr.param
        x: 12; width: pickr.width - 24; height: pickr.height
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        text: pickr.face.now(pickr.param).text
        color: "#efe6c8"
        font { family: Theme.fontFamily; pixelSize: 10; weight: Font.DemiBold }
    }
    MouseArea {
        id: area
        objectName: "m2ChoiceArea_" + pickr.param
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: (m) => {
            const alt = (m.modifiers & Qt.AltModifier) !== 0
            if (m.x < 14) pickr.go(pickr.step - 1, alt)
            else if (m.x > width - 14) pickr.go(pickr.step + 1, alt)
            else pickr.go((pickr.step + 1) % Math.max(1, pickr.count), alt)
        }
    }
    Tip {
        scale: 1 / pickr.face.drawScale
        transformOrigin: Item.Top
        text: pickr.face.spec(pickr.param).name + ": " + pickr.face.now(pickr.param).text
        shown: area.containsMouse
        delay: 500
    }
}
