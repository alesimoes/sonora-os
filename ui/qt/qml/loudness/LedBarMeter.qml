// SPDX-License-Identifier: GPL-3.0-or-later
//
// A horizontal LED bar of the Sonora Loudness faceplate for one loudness reading
// (momentary or short-term), the scale in LUFS from `lo` to `hi`, a white tick
// at the target and the tolerance as the green stretch: segments under the
// target band are blue, within it green, over it amber, 3 LU over it red.
// An unlit bar with a dash is "no reading", never "quiet".
import QtQuick
import Sonora

Item {
    id: bar
    property string caption
    property string valueText: "--"
    property double level: -200
    property bool valid: false
    property double lo: -41
    property double hi: -14
    property double target: -23
    property double tolerance: 1
    property color ink: "#aeb5ae"
    readonly property int segments: 54
    implicitHeight: 24

    function toneOf(v) {
        const d = v - target
        return d > 3 ? Theme.alarm : d > tolerance ? Theme.caution : d < -tolerance ? Theme.accent : Theme.toneWithin
    }
    readonly property real fraction: Math.max(0, Math.min(1, (level - lo) / (hi - lo)))
    readonly property int litCount: valid && level > -199 ? Math.round(fraction * segments) : 0

    PlateLabel {
        id: cap
        anchors { left: parent.left; verticalCenter: parent.verticalCenter }
        width: 76
        text: bar.caption
        ink: bar.ink
    }
    Rectangle {
        id: well
        anchors { left: cap.right; right: readout.left; rightMargin: Theme.space2; verticalCenter: parent.verticalCenter }
        height: 12
        radius: 2
        color: "#0b0d0e"
        border.color: "#000000"
        Row {
            anchors { fill: parent; margins: 2 }
            spacing: 1
            Repeater {
                model: bar.segments
                Rectangle {
                    required property int index
                    width: (well.width - 4 - (bar.segments - 1)) / bar.segments
                    height: parent.height
                    radius: 1
                    readonly property bool lit: index < bar.litCount
                    color: lit ? bar.toneOf(bar.lo + (index + 0.5) / bar.segments * (bar.hi - bar.lo))
                               : "#1c2022"
                }
            }
        }
        Rectangle {
            x: well.width * Math.max(0, Math.min(1, (bar.target - bar.lo) / (bar.hi - bar.lo))) - 1
            y: -3; width: 2; height: well.height + 6
            color: "#e8ece6"
        }
    }
    Text {
        id: readout
        objectName: "ledBarValue"
        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
        width: 92
        horizontalAlignment: Text.AlignRight
        text: bar.valid ? bar.valueText + " LUFS" : "--"
        color: bar.valid ? "#ffcf6a" : "#5a5f5a"
        font { family: Theme.fontFamily; pixelSize: Theme.textBody; weight: Font.DemiBold; features: { "tnum": 1 } }
    }
}
