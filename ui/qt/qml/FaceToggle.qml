// SPDX-License-Identifier: GPL-3.0-or-later
//
// A bat toggle of a hardware-style faceplate: a hex nut and a lever that
// stands up or down, with what each position means printed above and below
// it by the panel. A click flips it; Alt-click is the default, as on every
// control. Bound to a two-step parameter (`param`, step 1 is up), or, with
// no parameter, to `up` and `flipped` for a switch of the host's (bypass).
import QtQuick
import Sonora

Item {
    id: tg
    required property FaceBridge face
    property string param: ""
    // Without a parameter: where the lever stands, and the click.
    property bool up: param !== "" ? face.now(param).step === 1 : false
    signal flipped()
    property string upLabel: ""
    property string downLabel: ""
    property color ink: "#2a2c2e"
    property int labelPx: 11
    property bool mini: false
    // What a hover says when the switch is not a parameter.
    property string hint: ""
    // Faded: a switch of a channel that is not playing. Its tooltip is not.
    property bool idle: false
    readonly property real faded: idle ? 0.32 : 1

    readonly property real nut: mini ? 14 : 20
    objectName: "faceToggle_" + (param !== "" ? param : "host")
    width: Math.max(nut + 8, upText.implicitWidth, downText.implicitWidth)
    height: nut + 40 + (upLabel !== "" ? labelPx + 6 : 0) + (downLabel !== "" ? labelPx + 6 : 0)
    visible: param === "" || face.has(param)

    Accessible.role: Accessible.CheckBox
    Accessible.name: param !== "" ? face.spec(param).name : hint
    Accessible.checked: up

    Text {
        id: upText
        anchors { horizontalCenter: parent.horizontalCenter; top: parent.top }
        text: tg.upLabel
        color: tg.ink
        opacity: (tg.up ? 1 : 0.8) * tg.faded
        font { family: Theme.fontFamily; pixelSize: tg.labelPx; letterSpacing: 0.8
               weight: tg.up ? Font.Bold : Font.Normal }
    }
    Text {
        id: downText
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom }
        text: tg.downLabel
        color: tg.ink
        opacity: (tg.up ? 0.8 : 1) * tg.faded
        font { family: Theme.fontFamily; pixelSize: tg.labelPx; letterSpacing: 0.8
               weight: tg.up ? Font.Normal : Font.Bold }
    }

    Item {
        id: sw
        objectName: "faceDrawing"
        opacity: tg.faded
        anchors.horizontalCenter: parent.horizontalCenter
        y: (tg.upLabel !== "" ? tg.labelPx + 6 : 0)
        width: tg.nut + 8
        height: tg.nut + 40
        // The nut.
        Rectangle {
            anchors.centerIn: parent
            width: tg.nut; height: width; radius: 4
            rotation: 45
            border.color: "#55585b"
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#e9eaeb" }
                GradientStop { position: 1.0; color: "#8f9296" }
            }
        }
        Rectangle {
            anchors.centerIn: parent
            width: tg.nut * 0.62; height: width; radius: width / 2
            color: "#2b2d2f"
        }
        // The lever: from the hub to its rounded tip, up or down.
        Rectangle {
            objectName: "faceToggleLever"
            anchors.horizontalCenter: parent.horizontalCenter
            width: tg.mini ? 5 : 7
            height: tg.mini ? 15 : 20
            radius: width / 2
            y: tg.up ? parent.height / 2 - height : parent.height / 2
            border.color: "#6b6e72"
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0.0; color: "#b9bcbf" }
                GradientStop { position: 0.45; color: "#ffffff" }
                GradientStop { position: 1.0; color: "#9a9da1" }
            }
        }
    }

    MouseArea {
        id: area
        objectName: "faceToggleArea_" + (tg.param !== "" ? tg.param : "host")
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: (m) => {
            if (tg.param === "") { tg.flipped(); return }
            if (m.modifiers & Qt.AltModifier) tg.face.reset(tg.param)
            else tg.face.pick(tg.param, tg.up ? 0 : 1)
        }
    }
    Tip {
        scale: 1 / tg.face.drawScale
        transformOrigin: Item.Top
        text: tg.param !== "" ? tg.face.spec(tg.param).name + ": " + tg.face.now(tg.param).text + (tg.face.help(tg.param) !== "" ? "\n" + tg.face.help(tg.param) : "") : tg.hint
        shown: area.containsMouse
        delay: 500
    }
}
