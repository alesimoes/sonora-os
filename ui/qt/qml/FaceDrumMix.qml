// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Drum Trigger's mix, the control used most: a wide slider with words at
// its ends (the track, the kit) instead of a knob. Drag, wheel (Shift: fine),
// Alt-click for the default, double-click to type a value.
import QtQuick
import Sonora

Item {
    id: mix
    required property FaceBridge face
    property string param: "mix"
    property color ink: "#d9dcde"
    readonly property real position: face.now(param).position

    objectName: "face_" + param
    z: typer.visible ? 50 : 0
    width: 250
    height: 30

    Text {
        id: left
        anchors.verticalCenter: parent.verticalCenter
        text: "TRACK"; color: mix.ink
        font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold; letterSpacing: 1.2 }
    }
    Item {
        id: travel
        x: 44
        width: mix.width - 112
        height: parent.height
        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: parent.width; height: 4; radius: 2; color: "#0b0c0d" }
        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: parent.width * mix.position; height: 4; radius: 2; color: "#5be37a" }
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            x: parent.width * mix.position - width / 2
            width: 12; height: 22; radius: 2
            color: "#c9ccce"; border.color: "#0b0c0d"
        }
        MouseArea {
            objectName: "faceSlider_" + mix.param
            anchors { fill: parent; leftMargin: -6; rightMargin: -6 }
            preventStealing: true
            hoverEnabled: true
            id: area
            function set(mx) { mix.face.move(mix.param, Math.max(0, Math.min(1, (mx - 6) / travel.width))) }
            onPressed: (m) => {
                if (m.modifiers & Qt.AltModifier) { mix.face.reset(mix.param); return }
                mix.face.begin()
                set(m.x)
            }
            onPositionChanged: (m) => { if (pressed && !(m.modifiers & Qt.AltModifier)) set(m.x) }
            onReleased: (m) => { if (!(m.modifiers & Qt.AltModifier)) mix.face.end() }
            onDoubleClicked: typer.begin()
            onWheel: (w) => {
                if (!mix.face.wheelEnabled) { w.accepted = false; return }
                const step = (w.modifiers & Qt.ShiftModifier ? 0.001 : 0.01) * (w.angleDelta.y > 0 ? 1 : -1)
                mix.face.begin()
                mix.face.move(mix.param, Math.max(0, Math.min(1, mix.position + step)))
                mix.face.end()
            }
        }
        Tip {
            scale: 1 / mix.face.drawScale
            transformOrigin: Item.Top
            text: mix.face.hint(mix.param)
            shown: area.containsMouse && !area.pressed
            delay: 500
        }
    }
    Text {
        x: travel.x + travel.width + 10
        anchors.verticalCenter: parent.verticalCenter
        text: "KIT  " + mix.face.shownText(mix.param); color: mix.ink
        font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold; letterSpacing: 1.2 }
    }
    FaceTyper {
        id: typer
        face: mix.face
        param: mix.param
        anchors.centerIn: parent
    }
}
