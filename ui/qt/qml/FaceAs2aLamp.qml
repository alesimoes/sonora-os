// SPDX-License-Identifier: GPL-3.0-or-later
//
// The pilot lamp of the AS-2A faceplate: a silver bezel, a red lens and a
// soft glow. It is lit (80 %) while the plug-in processes and brightens with
// the reduction (100 % at 10 dB), through the same two one-pole smoothers as
// the needle, so it never flickers; bypassed it is dark. A click, or Space
// or Enter with focus, bypasses the insert, as the plug-in header does.
// `level` is the target, 0 to 1, from the plug-in's lamp value.
import QtQuick
import Sonora

Item {
    id: lp
    property bool bypassed: false
    property real level: 0.8
    signal clicked()

    readonly property real target: bypassed ? 0 : Math.max(0, Math.min(1, level))
    property real stage1: 0
    property real stage2: 0
    readonly property real brightness: stage2
    readonly property bool moving: Math.abs(target - stage2) > 0.002 || Math.abs(stage1 - stage2) > 0.002
    function advance(ms) {
        const a = 1 - Math.exp(-ms / 45.2)
        stage1 += (target - stage1) * a
        stage2 += (stage1 - stage2) * a
    }
    function settle() { stage1 = target; stage2 = target }
    Component.onCompleted: settle()

    objectName: "as2aLamp"
    width: 40; height: 40
    activeFocusOnTab: true
    Accessible.role: Accessible.Button
    Accessible.name: "Power lamp"
    Accessible.description: bypassed ? "BYPASSED. Click to process" : "ON. Click to bypass"
    Accessible.onPressAction: lp.clicked()

    FrameAnimation {
        running: lp.visible && lp.moving
        onTriggered: lp.advance(frameTime * 1000)
    }

    // The glow: three discs stand in for a blur.
    Repeater {
        model: 3
        Rectangle {
            required property int index
            anchors.centerIn: parent
            width: 36 - index * 6; height: width; radius: width / 2
            color: "#ff3b2a"
            opacity: lp.brightness * 0.12
        }
    }
    Rectangle {
        anchors.centerIn: parent
        width: 24; height: 24; radius: 12
        border.color: "#6b6e72"
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#e4e6e8" }
            GradientStop { position: 1.0; color: "#a2a5a9" }
        }
    }
    // The lens: dark red off, then the lamp's colour, brighter with the reduction.
    Rectangle {
        anchors.centerIn: parent
        width: 16; height: 16; radius: 8
        color: "#5a1512"
        border.color: "#3a0d0b"
        Rectangle {
            objectName: "as2aLampLens"
            anchors.fill: parent; radius: 8
            color: "#ff3b2a"
            opacity: lp.brightness
        }
        Rectangle {
            x: 3; y: 2.5; width: 5; height: 3.5; radius: 2
            color: "#80ffffff"
        }
    }
    Rectangle {
        anchors.centerIn: parent
        width: 32; height: 32; radius: 16
        color: "transparent"
        border.width: 2
        border.color: Theme.accent
        visible: lp.activeFocus
    }
    MouseArea {
        objectName: "as2aLampArea"
        anchors.centerIn: parent
        width: 28; height: 28
        cursorShape: Qt.PointingHandCursor
        onClicked: lp.clicked()
    }
    Keys.onPressed: (e) => {
        if (e.key === Qt.Key_Space || e.key === Qt.Key_Return || e.key === Qt.Key_Enter) {
            lp.clicked()
            e.accepted = true
        }
    }
}
