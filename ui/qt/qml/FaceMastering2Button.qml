// SPDX-License-Identifier: GPL-3.0-or-later
//
// A small lit button of the AS Mastering faceplate: lit while what it names is
// in force. Bound to a two-step parameter (`param`, step 1 is lit), or, with
// none, to `lit` and `clicked`. Space and Return press it; Alt-click is the
// parameter's default, as on every control.
import QtQuick
import Sonora

Rectangle {
    id: btn
    required property FaceBridge face
    property string param: ""
    property bool lit: param !== "" ? face.now(param).step === 1 : false
    property string textOn: ""
    property string textOff: textOn
    property color lamp: "#d9a441"
    property int textPx: 10
    property string hint: param !== "" ? face.spec(param).name + ": " + (lit ? textOn : textOff) : ""
    signal clicked()
    function press(alt) {
        if (param === "") clicked()
        else if (alt) face.reset(param)
        else face.pick(param, lit ? 0 : 1)
    }

    objectName: "m2Button_" + (param !== "" ? param : "host")
    width: 44; height: 20; radius: 3
    visible: param === "" || face.has(param)
    opacity: enabled ? 1 : 0.4
    color: lit ? lamp : "#15181c"
    border.color: activeFocus ? "#ffffff" : lit ? Qt.lighter(lamp, 1.25) : "#3b424a"
    activeFocusOnTab: true
    Keys.onSpacePressed: press(false)
    Keys.onReturnPressed: press(false)
    Accessible.role: Accessible.Button
    Accessible.name: param !== "" ? face.spec(param).name : btn.textOn
    Accessible.checked: lit

    Text {
        anchors.fill: parent
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        text: btn.lit ? btn.textOn : btn.textOff
        color: btn.lit ? "#15181c" : "#b9b39f"
        font { family: Theme.fontFamily; pixelSize: btn.textPx; weight: Font.Bold }
    }
    MouseArea {
        id: area
        objectName: "m2ButtonArea_" + (btn.param !== "" ? btn.param : "host")
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: (m) => btn.press((m.modifiers & Qt.AltModifier) !== 0)
    }
    Tip {
        scale: 1 / btn.face.drawScale
        transformOrigin: Item.Top
        text: btn.hint
        shown: area.containsMouse
        delay: 500
    }
}
