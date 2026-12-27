// SPDX-License-Identifier: GPL-3.0-or-later
//
// How far a detector stands from the point where the unit starts to work: a
// bar over -24 to +24 dB with the trigger point marked in its middle. Left of
// the mark nothing is reduced; what passes it is lit. With no data the bar is
// empty and says "--", never a quiet level.
import QtQuick
import Sonora

Item {
    id: bar
    // {valid, value} in dB over the trigger, from FaceBridge.meterValues.
    property var level: ({ valid: false, value: 0 })
    property color ink: "#eef1f4"
    readonly property real spanDb: 24
    readonly property bool valid: level.valid === true
    readonly property real fraction: valid ? Math.max(0, Math.min(1, 0.5 + level.value / (2 * spanDb))) : 0
    readonly property string text: valid ? (level.value > 0 ? "+" : "") + level.value.toFixed(1) + " dB" : "--"
    implicitWidth: 170
    implicitHeight: 28

    Accessible.role: Accessible.ProgressBar
    Accessible.name: "Sibilance against the trigger point"
    Accessible.description: bar.text

    Text {
        anchors { left: parent.left; top: parent.top }
        text: "SIBILANCE"; color: bar.ink
        font { family: Theme.fontFamily; pixelSize: 9; letterSpacing: 1.2; weight: Font.DemiBold }
    }
    Text {
        objectName: "faceTriggerText"
        anchors { right: parent.right; top: parent.top }
        text: bar.text; color: bar.ink
        font { family: Theme.fontFamily; pixelSize: 9; features: { "tnum": 1 } }
    }
    Rectangle {
        id: track
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: 11; radius: 2
        color: "#14181c"; border.color: "#050507"
        Rectangle {
            objectName: "faceTriggerUnder"
            x: 2; y: 2; height: parent.height - 4
            width: (parent.width - 4) * Math.min(0.5, bar.fraction)
            color: "#7f93a6"
        }
        Rectangle {
            objectName: "faceTriggerOver"
            x: 2 + (parent.width - 4) * 0.5; y: 2; height: parent.height - 4
            width: (parent.width - 4) * Math.max(0, bar.fraction - 0.5)
            color: "#e3a23b"
        }
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            y: -3; width: 2; height: parent.height + 3
            color: bar.ink
        }
    }
}
