// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Vocal Rider's fader (ADR-0416): the cap stands where the unit's gain
// stands, from its "ride" meter, on a scale of +12 to -12 dB. The stretch
// outside RANGE DOWN and RANGE UP is dimmed. It is a meter, not a control: it
// cannot be dragged. With no frame the cap is gone and it says NO DATA, never
// a resting 0 that would read as a unit doing nothing.
import QtQuick
import Sonora

Item {
    id: win
    required property FaceBridge face
    property bool bypassed: false
    readonly property real spanDb: 12
    readonly property var ride: face.meterValues["ride"]
    readonly property var active: face.meterValues["active"]
    readonly property bool valid: !bypassed && ride !== undefined && ride.valid === true
    readonly property real travelTop: 30
    readonly property real travel: 128
    // The range knobs run -12..0 and 0..12 dB, linear.
    readonly property real downDb: -12 + 12 * face.now("range_min").position
    readonly property real upDb: 12 * face.now("range_max").position
    implicitWidth: 110
    implicitHeight: 210

    function yOf(db) { return travelTop + (spanDb - Math.max(-spanDb, Math.min(spanDb, db))) / (2 * spanDb) * travel }

    Rectangle {
        anchors.fill: parent
        radius: 3
        color: "#1b1c1e"; border.color: "#050507"
    }
    Text {
        width: parent.width; y: 6
        horizontalAlignment: Text.AlignHCenter
        text: "FADER dB"
        color: "#c9c4b6"
        font { family: Theme.fontFamily; pixelSize: 9; letterSpacing: 1.2 }
    }
    // The scale, left of the slot.
    Repeater {
        model: [12, 6, 0, -6, -12]
        Item {
            id: mark
            required property int modelData
            y: win.yOf(modelData)
            Text {
                x: 6; y: -height / 2; width: 24
                horizontalAlignment: Text.AlignRight
                text: mark.modelData > 0 ? "+" + mark.modelData : mark.modelData
                color: "#c9c4b6"
                font { family: Theme.fontFamily; pixelSize: 9; features: { "tnum": 1 } }
            }
            Rectangle { x: 36; width: 40; height: 1; color: mark.modelData === 0 ? "#9a958a" : "#4a4843" }
        }
    }
    // The slot, and the stretch the range allows.
    Rectangle { x: 54; y: win.travelTop; width: 4; height: win.travel; radius: 2; color: "#07080a" }
    Rectangle {
        objectName: "faceRiderRange"
        x: 54; width: 4; radius: 2
        y: win.yOf(win.upDb)
        height: Math.max(0, win.yOf(win.downDb) - y)
        color: "#8a7f66"
    }
    Rectangle {
        id: cap
        objectName: "faceRiderCap"
        visible: win.valid
        x: 36; width: 40; height: 14; radius: 2
        y: win.yOf(win.valid ? win.ride.value : 0) - height / 2
        color: "#d8d4ca"; border.color: "#3a3833"
        Rectangle { anchors.centerIn: parent; width: parent.width - 8; height: 2; color: "#c0392b" }
        Behavior on y { SmoothedAnimation { duration: 80; velocity: -1 } }
    }
    Text {
        objectName: "faceRiderValue"
        width: parent.width; y: 172
        horizontalAlignment: Text.AlignHCenter
        text: !win.valid ? "--" : (win.ride.value > 0.05 ? "+" : "") + (Math.abs(win.ride.value) < 0.05 ? "0.0" : win.ride.value.toFixed(1)) + " dB"
        color: "#f0ead8"
        font { family: Theme.fontFamily; pixelSize: 12; features: { "tnum": 1 } }
    }
    Text {
        objectName: "faceRiderState"
        width: parent.width; y: 192
        horizontalAlignment: Text.AlignHCenter
        readonly property bool riding: win.active !== undefined && win.active.valid === true && win.active.value >= 0.5
        text: win.bypassed ? "BYPASSED" : !win.valid ? "NO DATA" : riding ? "RIDING" : "IDLE"
        color: win.valid && riding ? "#ffb02e" : "#7f7a70"
        font { family: Theme.fontFamily; pixelSize: 9; letterSpacing: 1.2 }
    }
}
