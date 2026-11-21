// SPDX-License-Identifier: GPL-3.0-or-later
//
// Gain reduction as a vertical bar, 0 dB at the top and 24 dB at the foot
// (docs/design/response-graphs.md section 5). The peak tick holds 1.5 s, then
// falls 20 dB/s; a click clears it. Past 24 dB the bar clamps and its last
// two pixels go dark for one frame, once, to say "over range".
//
// No value, no bar: a bar at zero would read as a plugin doing nothing.
import QtQuick
import Sonora

Item {
    id: meter
    property bool valid: false
    property real value: 0        // dB of reduction, positive
    readonly property real range: 24
    property real peak: 0
    property real peakAt: 0
    property bool blink: false
    implicitWidth: 44
    implicitHeight: 200

    readonly property real wellH: height - 20
    function yOf(db) { return 6 + wellH * Math.max(0, Math.min(range, db)) / range }
    readonly property string readout: valid ? value.toFixed(1) + " dB gain reduction" : "no gain reduction data"

    onValueChanged: {
        if (!valid) return
        const now = Date.now()
        const held = peak - 20 * Math.max(0, (now - peakAt - 1500) / 1000)
        if (value >= held) { peak = value; peakAt = now } else { peak = Math.max(0, held); peakAt = now - 1500 }
        if (value > range) { blink = true; blinkOff.restart() }
    }
    // One frame of "over range", not a continuous animation.
    Timer { id: blinkOff; interval: 33; onTriggered: meter.blink = false }

    Accessible.role: Accessible.ProgressBar
    Accessible.name: "Gain reduction"
    Accessible.description: meter.readout

    Rectangle {
        x: 4; y: 6; width: 14; height: meter.wellH
        radius: 2
        color: Theme.meterWell
        border.color: Theme.borderSubtle
        Rectangle {
            x: 1; y: 1; width: 12
            height: meter.valid ? Math.max(0, meter.yOf(meter.value) - 6 - (meter.blink ? 2 : 0) - 1) : 0
            color: Theme.graphThreshold
        }
    }
    // Ticks and labels.
    Repeater {
        model: [0, 3, 6, 10, 15, 20, 24]
        Item {
            required property int modelData
            y: meter.yOf(modelData)
            Rectangle { x: 18; width: 5; height: 1; color: Theme.textTertiary }
            Text {
                objectName: "grTick"
                x: 26; y: -5
                text: parent.modelData
                color: Theme.textTertiary
                // The level meters' tick font (LevelMeter.qml).
                font { family: Theme.fontFamily; pixelSize: Theme.textOverline; features: { "tnum": 1 } }
            }
        }
    }
    Rectangle {
        visible: meter.valid && meter.peak > 0
        x: 3; width: 16; height: 2
        y: meter.yOf(meter.peak) - 1
        color: Theme.graphText
    }
    Text {
        objectName: "grLabel"
        x: 4; y: 6 + meter.wellH + 3
        text: "GR"
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.DemiBold }
    }
    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        onClicked: { meter.peak = 0 }
        Rectangle {
            visible: parent.containsMouse && meter.valid
            x: 22; y: Math.max(0, meter.yOf(meter.value) - 20)
            width: tip.implicitWidth + 8; height: 16; radius: 2
            color: Theme.window
            border.color: Theme.graphBorder
            Text {
                id: tip
                anchors.centerIn: parent
                text: "GR " + meter.value.toFixed(1) + " dB"
                color: Theme.graphText
                font { family: Theme.fontFamily; pixelSize: 10 }
            }
        }
    }
}
