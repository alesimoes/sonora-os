// SPDX-License-Identifier: GPL-3.0-or-later
//
// A lit push button of a console panel: a cap with a lamp bar across its top
// and its legend under it. Bound to a two-step parameter (`param`), to one
// position of a choice (`param` and `chooses`, a radio button of a group), or,
// with no parameter, to `lit` and `clicked` for a switch of the host's (the
// unit's IN). Space and Return press it; Alt-click is the default.
import QtQuick
import Sonora

Item {
    id: btn
    required property FaceBridge face
    property string param: ""
    // The step this button selects; -1: it toggles a two-step parameter.
    property int chooses: -1
    property bool lit: param === "" ? false : face.now(param).step === (chooses < 0 ? 1 : chooses)
    property string text: ""
    property color lamp: "#f2b33d"
    property string hint: ""
    property string hostId: "host"
    signal clicked()

    function press(alt) {
        if (param === "") clicked()
        else if (alt) face.reset(param)
        else face.pick(param, chooses >= 0 ? chooses : (lit ? 0 : 1))
    }

    objectName: "faceButton_" + (param !== "" ? param + (chooses >= 0 ? "_" + chooses : "") : hostId)
    width: 40; height: 26
    visible: param === "" || face.has(param)
    activeFocusOnTab: true
    Keys.onSpacePressed: press(false)
    Keys.onReturnPressed: press(false)
    Accessible.role: Accessible.CheckBox
    Accessible.name: param !== "" ? face.spec(param).name + (text !== "" ? " " + text : "") : text
    Accessible.checked: lit

    Rectangle {
        id: cap
        anchors.fill: parent
        radius: 3
        border.color: btn.activeFocus ? "#3fc1b0" : "#22262a"
        border.width: btn.activeFocus ? 2 : 1
        gradient: Gradient {
            GradientStop { position: 0.0; color: btn.lit ? "#f6f3e8" : "#cfccc2" }
            GradientStop { position: 1.0; color: btn.lit ? "#d9d5c6" : "#a7a49b" }
        }
        Rectangle {
            objectName: "faceButtonLamp"
            anchors.horizontalCenter: parent.horizontalCenter
            y: 3
            width: parent.width - 10; height: 3; radius: 1.5
            color: btn.lit ? btn.lamp : "#4a4c4e"
        }
        Text {
            objectName: "faceButtonText"
            anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 3 }
            text: btn.text
            color: "#1d2023"
            font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold; letterSpacing: 0.5 }
        }
    }
    MouseArea {
        id: area
        objectName: "faceButtonArea_" + btn.objectName.substring(11)
        anchors.centerIn: parent
        width: Math.max(34, parent.width); height: Math.max(24, parent.height)
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        // A press puts the hint away until the pointer comes back: it would
        // otherwise cover the controls around the one just set.
        property bool used: false
        onPressed: used = true
        onExited: used = false
        onClicked: (m) => { btn.forceActiveFocus(); btn.press((m.modifiers & Qt.AltModifier) !== 0) }
    }
    Tip {
        objectName: "faceButtonTip"
        scale: 1 / btn.face.drawScale
        transformOrigin: Item.Top
        text: btn.param !== "" ? btn.face.spec(btn.param).name + ": " + btn.face.now(btn.param).text + "\n" + btn.face.help(btn.param) : btn.hint
        shown: area.containsMouse && !area.used
        delay: 500
    }
}
