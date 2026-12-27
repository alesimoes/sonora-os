// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Stereo Lock's two-state switch with its lamp (CENTRE and SOLO on a band,
// BYPASS and LINK BANDS on the panel): lit while the thing is working. Bound to a two-step parameter
// (`param`), or, with none, to `on` and `flipped` for a switch of the host's.
// Space and Return flip it; Alt-click is the default, as on every control.
import QtQuick
import Sonora

Item {
    id: sw
    required property FaceBridge face
    property string param: ""
    property bool lit: param !== "" ? face.now(param).step === 1 : false
    signal flipped()
    property string textOn: "ON"
    property string textOff: "OFF"
    property string name: param !== "" ? face.spec(param).name : "Bypass"
    property string hint: ""
    property string hostId: "host"  // which one of the panel's own switches, with no parameter
    property color ink: "#efe6c8"
    function flip(alt) {
        if (param === "") flipped()
        else if (alt) face.reset(param)
        else face.pick(param, lit ? 0 : 1)
    }

    objectName: "stereoLockSwitch_" + (param !== "" ? param : hostId)
    width: 88; height: 26
    visible: param === "" || face.has(param)
    activeFocusOnTab: true
    Keys.onSpacePressed: flip(false)
    Keys.onReturnPressed: flip(false)
    Accessible.role: Accessible.CheckBox
    Accessible.name: name
    Accessible.checked: lit

    Rectangle {
        anchors.fill: parent
        radius: 4
        color: "#171b1e"
        border.color: sw.activeFocus ? "#3fd0c4" : "#27323a"
        border.width: sw.activeFocus ? 2 : 1
    }
    Rectangle {
        objectName: "stereoLockLamp"
        x: 8; y: (parent.height - height) / 2
        width: 10; height: 10; radius: 5
        color: sw.lit ? "#3fd0c4" : "#2a4a47"
    }
    Text {
        x: 24; width: parent.width - 28; height: parent.height
        verticalAlignment: Text.AlignVCenter
        text: sw.lit ? sw.textOn : sw.textOff
        color: sw.ink
        font { family: Theme.fontFamily; pixelSize: 11; weight: Font.Bold; letterSpacing: 0.8 }
    }
    MouseArea {
        id: area
        objectName: "stereoLockSwitchArea_" + (sw.param !== "" ? sw.param : sw.hostId)
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: (m) => { sw.forceActiveFocus(); sw.flip((m.modifiers & Qt.AltModifier) !== 0) }
    }
    Tip {
        scale: 1 / sw.face.drawScale
        transformOrigin: Item.Top
        text: sw.param !== "" ? sw.name + ": " + sw.face.now(sw.param).text + "\n" + sw.face.help(sw.param) : sw.hint
        shown: area.containsMouse
        delay: 500
    }
}
