// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Tuner's display: the note it hears with the cents it is off, the note it
// pulls to, and the correction applied, from the plug-in's own meters
// ("heard" and "target" are MIDI numbers, below 0 when no voice is followed;
// "correction" is in cents). Dashes when there is no voice or no frame: a
// note left standing would read as one still sung.
import QtQuick
import Sonora

Item {
    id: win
    required property FaceBridge face
    property color ink: "#e9f2ec"
    implicitWidth: 300
    implicitHeight: 74

    readonly property var names: ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]
    function reading(id) {
        const m = face.meterValues[id]
        return m !== undefined && m.valid === true ? m.value : NaN
    }
    readonly property real heard: reading("heard")
    readonly property real target: reading("target")
    readonly property real correction: reading("correction")
    readonly property bool voiced: heard >= 0 && target >= 0
    readonly property int nearest: voiced ? Math.round(heard) : -1
    readonly property int cents: voiced ? Math.round((heard - nearest) * 100) : 0
    // MIDI 69 is A4.
    function noteName(midi) { return names[midi % 12] + (Math.floor(midi / 12) - 1) }
    function signed(n) { return (n > 0 ? "+" : "") + n }

    Rectangle {
        anchors.fill: parent
        radius: 3
        color: "#0f1613"; border.color: "#050507"
    }
    component Cell: Item {
        property string caption: ""
        property string value: ""
        property string named: ""
        property int px: 22
        height: win.height
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            y: 8
            text: parent.caption
            color: win.ink; opacity: 0.7
            font { family: Theme.fontFamily; pixelSize: 9; letterSpacing: 1.2 }
        }
        Text {
            objectName: parent.named
            anchors.horizontalCenter: parent.horizontalCenter
            y: 24
            text: parent.value
            color: win.voiced ? "#7fe0a6" : "#3c5347"
            font { family: Theme.fontFamily; pixelSize: parent.px; weight: Font.Bold; features: { "tnum": 1 } }
        }
    }
    Cell {
        x: 0; width: 120
        caption: "HEARD"; named: "faceTunerHeard"
        value: win.voiced ? win.noteName(win.nearest) + " " + win.signed(win.cents) + " c" : "--"
    }
    Cell {
        x: 120; width: 80
        caption: "NOTE"; named: "faceTunerTarget"
        value: win.voiced ? win.noteName(Math.round(win.target)) : "--"
    }
    Cell {
        x: 200; width: 100
        caption: "CORRECTION"; named: "faceTunerCorrection"
        value: win.voiced && !isNaN(win.correction) ? win.signed(Math.round(win.correction)) + " c" : "--"
    }
    // How far off the voice is: the middle is on the note, the ends 50 cents.
    Rectangle {
        x: 14; y: 60; width: 92; height: 3; radius: 1.5
        color: "#24322b"
        Rectangle { x: parent.width / 2 - 0.5; y: -3; width: 1; height: 9; color: win.ink; opacity: 0.6 }
        Rectangle {
            visible: win.voiced
            x: parent.width / 2 + win.cents / 50 * (parent.width / 2) - width / 2
            y: -2; width: 5; height: 7; radius: 2
            color: Math.abs(win.cents) <= 10 ? "#7fe0a6" : "#ffb02e"
        }
    }
    Text {
        x: 210; y: 57
        text: "FOR ONE VOICE"
        color: win.ink; opacity: 0.6
        font { family: Theme.fontFamily; pixelSize: 8; letterSpacing: 1.0 }
    }
}
