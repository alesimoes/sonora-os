// SPDX-License-Identifier: GPL-3.0-or-later
//
// A rocker switch. With `param`, a two-step parameter (step 1 is on); without,
// a switch of the host's (`engaged` and `flipped`: the power switch as bypass). A
// switch that is only drawn says `live: false`: no hover and no tab stop.
import QtQuick
import Sonora

Item {
    id: rocker
    required property FaceBridge face
    property string param: ""
    property bool engaged: param !== "" ? face.now(param).step === 1 : true
    property bool live: true
    property string hint: ""
    signal flipped()

    objectName: "faceRocker_" + (param !== "" ? param : "host")
    width: 24
    height: 36
    visible: param === "" || face.has(param)
    activeFocusOnTab: live
    Accessible.ignored: !live
    Accessible.role: Accessible.CheckBox
    Accessible.name: param !== "" ? face.spec(param).name : hint
    Accessible.checked: engaged

    function flip(modifiers) {
        if (param === "") flipped()
        else if (modifiers & Qt.AltModifier) face.reset(param)
        else face.pick(param, engaged ? 0 : 1)
    }
    Keys.onSpacePressed: if (live) flip(Qt.NoModifier)

    Rectangle {
        anchors.centerIn: parent
        width: 18; height: 32; radius: 3
        color: "#0b0b0b"
        border.color: rocker.activeFocus ? "#5aa9e6" : "#6b6e73"
        // The half that stands proud catches the light.
        Rectangle {
            x: 2; y: 2; width: 14; height: 14; radius: 2
            color: rocker.engaged ? "#4a4845" : "#161514"
        }
        Rectangle {
            x: 2; y: 16; width: 14; height: 14; radius: 2
            color: rocker.engaged ? "#161514" : "#4a4845"
        }
    }
    MouseArea {
        id: area
        objectName: "faceRockerArea_" + (rocker.param !== "" ? rocker.param : "host")
        anchors.fill: parent
        enabled: rocker.live
        hoverEnabled: rocker.live
        cursorShape: rocker.live ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: (m) => rocker.flip(m.modifiers)
    }
    Tip {
        scale: 1 / rocker.face.drawScale
        transformOrigin: Item.Top
        text: rocker.param !== "" ? rocker.face.hint(rocker.param) : rocker.hint
        shown: area.containsMouse
        delay: 500
    }
}
