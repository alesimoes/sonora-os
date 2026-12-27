// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Imager's meters: the correlation of the output, how much of it a sum to
// mono loses, and the width of each band. All read what the plug-in measures
// at its output. A value outside its meter's range means nothing to read
// (silence, a mono strip; imager.h), and shows as a dash.
import QtQuick
import Sonora

Item {
    id: win
    required property FaceBridge face
    property color ink: "#e6e8ea"
    implicitWidth: 260
    implicitHeight: 110

    // NaN: no meter, no frame, or nothing to read.
    function reading(id, low, high) {
        const m = face.meterValues[id]
        return m !== undefined && m.valid === true && m.value >= low && m.value <= high ? m.value : NaN
    }
    readonly property real correlation: reading("correlation", -1, 1)
    readonly property real monoLoss: reading("mono_loss", -200, 0)
    // Under zero the sides cancel more than they add when summed.
    readonly property bool cancels: correlation < 0
    readonly property color good: "#7fc8e0"
    readonly property color warn: "#ff6a4d"

    Rectangle {
        anchors.fill: parent
        radius: 3
        color: "#12161a"; border.color: "#050507"
    }
    component Word: Text {
        color: win.ink; opacity: 0.75
        font { family: Theme.fontFamily; pixelSize: 9; letterSpacing: 0.8 }
    }
    component Figure: Text {
        color: win.good
        font { family: Theme.fontFamily; pixelSize: 11; weight: Font.Bold; features: { "tnum": 1 } }
    }

    Word { x: 10; y: 8; text: "CORRELATION" }
    Figure {
        objectName: "faceImagerCorrelation"
        x: 122 - width; y: 6
        text: isNaN(win.correlation) ? "--" : (win.correlation > 0 ? "+" : "") + win.correlation.toFixed(2)
        color: win.cancels ? win.warn : win.good
    }
    Word { x: 134; y: 8; text: "MONO LOSS" }
    Figure {
        objectName: "faceImagerMonoLoss"
        x: 250 - width; y: 6
        text: isNaN(win.monoLoss) ? "--" : win.monoLoss.toFixed(1) + " dB"
        color: win.cancels ? win.warn : win.good
    }
    // -1 at the left, 0 in the middle, +1 at the right.
    Rectangle {
        x: 10; y: 30; width: 240; height: 5; radius: 2
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0.0; color: "#5a2a22" }
            GradientStop { position: 0.5; color: "#2b3238" }
            GradientStop { position: 1.0; color: "#24434e" }
        }
        Rectangle {
            visible: !isNaN(win.correlation)
            x: (win.correlation + 1) / 2 * parent.width - width / 2
            y: -3; width: 4; height: 11; radius: 2
            color: win.cancels ? win.warn : win.good
        }
    }
    Repeater {
        model: [{ id: "low", label: "LOW" }, { id: "mid", label: "MID" }, { id: "high", label: "HIGH" }]
        Item {
            id: band
            required property var modelData
            required property int index
            readonly property real width_percent: win.reading(modelData.id, 0, 200)
            y: 46 + index * 20
            Word { x: 10; y: 1; text: band.modelData.label }
            Rectangle {
                x: 48; y: 4; width: 150; height: 6; radius: 2
                color: "#232a30"
                Rectangle {
                    width: isNaN(band.width_percent) ? 0 : parent.width * band.width_percent / 200
                    height: parent.height; radius: 2
                    // Past 100 % the side is louder than the mid.
                    color: band.width_percent > 100 ? win.warn : win.good
                }
                Rectangle { x: parent.width / 2; y: -2; width: 1; height: 10; color: win.ink; opacity: 0.6 }
            }
            Figure {
                objectName: "faceImagerWidth_" + band.modelData.id
                x: 250 - width; y: 0
                text: isNaN(band.width_percent) ? "--" : Math.round(band.width_percent) + " %"
            }
        }
    }
}
