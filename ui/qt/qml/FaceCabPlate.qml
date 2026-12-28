// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the speaker is, from the catalogue: size, power, magnet, impedance,
// resonance, range, sensitivity. A figure without a source is left out.
import QtQuick
import Sonora

Rectangle {
    id: plate
    property var speaker: null
    // How many of them the cabinet holds.
    property int count: 0

    function hertz(f) { return f >= 1000 ? f / 1000 + " kHz" : f + " Hz" }
    function figures(parts) { return parts.filter(p => p !== "").join("  /  ") }
    readonly property string build: speaker === null ? "" : figures([
        speaker.inches > 0 ? speaker.inches + " in" : "",
        speaker.watts > 0 ? speaker.watts + " W" : "",
        speaker.magnet,
        speaker.ohms > 0 ? speaker.ohms + " ohm each" : ""])
    readonly property string sound: speaker === null ? "" : figures([
        speaker.resonance > 0 ? "resonance " + hertz(speaker.resonance) : "",
        speaker.low > 0 && speaker.high > 0 ? hertz(speaker.low) + " to " + hertz(speaker.high) : "",
        speaker.sensitivity > 0 ? speaker.sensitivity + " dB (1 W, 1 m)" : ""])

    objectName: "faceCabPlate"
    visible: speaker !== null
    width: 434
    height: 68
    radius: 4
    color: "#c9ccd1"

    Text {
        x: 16; y: 6
        text: plate.speaker === null ? "" : plate.speaker.name
        color: "#141518"
        font { family: Theme.fontFamily; pixelSize: 20; weight: Font.Bold }
    }
    Text {
        anchors.right: parent.right
        anchors.rightMargin: 16
        y: 10
        text: plate.count + " x"
        color: "#141518"
        font { family: Theme.fontFamily; pixelSize: 14; weight: Font.Bold }
    }
    Text {
        x: 16; y: 34
        text: plate.build
        color: "#2b2d32"
        font { family: Theme.fontFamily; pixelSize: 11 }
    }
    Text {
        x: 16; y: 50
        text: plate.sound
        color: "#2b2d32"
        font { family: Theme.fontFamily; pixelSize: 11 }
    }
}
