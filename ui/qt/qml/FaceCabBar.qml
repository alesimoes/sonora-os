// SPDX-License-Identifier: GPL-3.0-or-later
//
// A horizontal slider of one parameter. `live` false: the parameter restarts
// the response, so it is set once, when the handle is let go.
import QtQuick
import Sonora

Item {
    id: bar
    property FaceBridge face
    property real maxDistance: 1
    property string param
    property string caption
    property bool live: true
    property real keyStep: 0.01
    // Where a handle not yet let go stands; -1: at the parameter.
    property real pending: -1
    readonly property real position: pending >= 0 ? pending : bar.face.now(param).position
    readonly property string shown: maxDistance > 1 ? (position * maxDistance).toFixed(1) + " cm"
                                                     : bar.face.shownText(param)
    function set(p) {
        const to = Math.max(0, Math.min(1, p))
        if (to === bar.face.now(param).position) return
        bar.face.begin()
        bar.face.move(param, to)
        bar.face.end()
    }
    objectName: "faceCabBar_" + param
    height: 40
    z: typer.visible ? 50 : 0
    visible: bar.face.has(param)
    activeFocusOnTab: true
    Accessible.role: Accessible.Slider
    Accessible.name: bar.face.spec(param).name
    Accessible.description: shown
    Keys.onLeftPressed: set(position - keyStep)
    Keys.onDownPressed: set(position - keyStep)
    Keys.onRightPressed: set(position + keyStep)
    Keys.onUpPressed: set(position + keyStep)

    component Label: Text {
        color: "#a9a69e"
        font { family: Theme.fontFamily; pixelSize: 10; weight: Font.Bold }
    }
    Label { text: bar.caption }
    Label { anchors.right: parent.right; text: bar.shown; color: "#eef0f4" }
    Rectangle { y: 26; width: parent.width; height: 4; radius: 2; color: "#44474f" }
    Rectangle {
        x: bar.position * bar.width - width / 2
        y: 20
        width: 16; height: 16; radius: 8
        color: "#d7d9de"
        border.color: bar.activeFocus ? "#e8a13a" : "#1c1d21"
    }
    MouseArea {
        objectName: "faceCabBarArea_" + bar.param
        y: 16
        x: -8
        width: parent.width + 16
        height: 24
        preventStealing: true
        function at(m) { return Math.max(0, Math.min(1, (m.x - 8) / bar.width)) }
        onPressed: (m) => {
            bar.forceActiveFocus()
            if (m.modifiers & Qt.AltModifier) { bar.face.reset(bar.param); return }
            if (bar.live) { bar.face.begin(); bar.face.move(bar.param, at(m)) }
            else bar.pending = at(m)
        }
        onPositionChanged: (m) => {
            if (bar.pending >= 0) bar.pending = at(m)
            else if (bar.live && bar.face.moving === bar.param) bar.face.move(bar.param, at(m))
        }
        onReleased: {
            if (bar.pending >= 0) {
                const to = bar.pending
                bar.pending = -1
                bar.set(to)
            } else if (bar.face.moving === bar.param) {
                bar.face.end()
            }
        }
        onCanceled: {
            bar.pending = -1
            if (bar.face.moving === bar.param) bar.face.end()
        }
        onDoubleClicked: typer.begin()
    }
    FaceTyper {
        id: typer
        face: bar.face
        param: bar.param
        anchors.horizontalCenter: parent.horizontalCenter
        y: 12
    }
}
