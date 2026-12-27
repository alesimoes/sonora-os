// SPDX-License-Identifier: GPL-3.0-or-later
//
// What is always in view on AS Mastering, whichever stage is open: the four
// controls for taste, what the low end stage is doing, the loudness, the peak
// and the distance to the target, and the ways of listening (A/B, Delta,
// Check), with the console's quality.
import QtQuick
import Sonora

Item {
    id: deck
    required property FaceBridge face
    property color ink: "#efe6c8"
    property string summary: ""
    property var fixes: []
    width: 832; height: 112

    // A reading, or "--": no frame yet, or the meter at its floor.
    function read(id, sign) {
        const m = face.meterValues[id]
        if (m === undefined || m.valid !== true || !isFinite(m.value) || m.value <= -59.9) return "--"
        return (sign && m.value > 0 ? "+" : "") + m.value.toFixed(1)
    }

    Repeater {
        model: [{ key: "m_bass", label: "BASS" }, { key: "m_bright", label: "BRIGHT" },
                { key: "m_width", label: "WIDTH" }, { key: "m_loud", label: "LOUD" }]
        FaceMastering2Cell {
            required property var modelData
            required property int index
            face: deck.face; param: modelData.key; label: modelData.label; ink: deck.ink
            x: 62 * index; y: 14; width: 62; height: 74
            knobSize: 40
        }
    }

    Rectangle {
        objectName: "m2LowEnd"
        x: 258; y: 0; width: 164; height: 110; radius: 3
        color: "#14181c"; border.color: "#0d1013"
        Text {
            x: 6; y: 4
            text: "LOW END CORRECTION, dB"
            color: deck.ink; opacity: 0.75
            font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold }
        }
        Rectangle { x: 6; y: 56; width: 152; height: 1; color: "#4a535c" }
        Repeater {
            model: 8
            Rectangle {
                required property int index
                readonly property real db: {
                    const v = deck.face.curveValue("low_end", index)
                    return isFinite(v) ? Math.max(-4, Math.min(4, v)) : 0
                }
                objectName: "m2LowBand_" + index
                x: 10 + 19 * index; width: 12
                height: Math.max(1, Math.abs(db) * 8.5)
                y: db >= 0 ? 56 - height : 57
                color: db >= 0 ? "#5fb3a1" : "#e8b65a"
            }
        }
        Text { x: 6; y: 95; text: "40"; color: deck.ink; opacity: 0.6; font { family: Theme.fontFamily; pixelSize: 9 } }
        Text {
            width: 158; y: 95; horizontalAlignment: Text.AlignRight
            text: "250 Hz"; color: deck.ink; opacity: 0.6; font { family: Theme.fontFamily; pixelSize: 9 }
        }
    }

    Repeater {
        model: [{ id: "lufs_i", label: "WHOLE", unit: "LUFS", sign: false },
                { id: "lufs_s", label: "NOW, 3 s", unit: "LUFS", sign: false },
                { id: "true_peak", label: "TRUE PEAK", unit: "dBTP", sign: true },
                { id: "gr", label: "REDUCTION", unit: "dB", sign: false },
                { id: "to_target", label: "TO TARGET", unit: "LU", sign: true }]
        Item {
            id: reading
            required property var modelData
            required property int index
            x: 432 + 58 * index; y: 0; width: 58; height: 48
            Text {
                width: parent.width; horizontalAlignment: Text.AlignHCenter
                fontSizeMode: Text.HorizontalFit; minimumPixelSize: 7
                text: reading.modelData.label; color: deck.ink; opacity: 0.75
                font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold }
            }
            Text {
                objectName: "m2Read_" + reading.modelData.id
                y: 13; width: parent.width; horizontalAlignment: Text.AlignHCenter
                text: deck.read(reading.modelData.id, reading.modelData.sign); color: deck.ink
                font { family: Theme.fontFamily; pixelSize: 16; weight: Font.Bold; features: { "tnum": 1 } }
            }
            Text {
                y: 34; width: parent.width; horizontalAlignment: Text.AlignHCenter
                text: reading.modelData.unit; color: deck.ink; opacity: 0.6
                font { family: Theme.fontFamily; pixelSize: 9 }
            }
        }
    }
    Text {
        objectName: "m2Summary"
        x: 434; y: 54; width: 286; height: 56
        wrapMode: Text.WordWrap; elide: Text.ElideRight; maximumLineCount: 4
        text: deck.summary + (deck.fixes.length > 0 ? "\nTo fix in the mix: " + deck.fixes.length + ", listed under 2 Analysis." : "")
        color: deck.ink; opacity: 0.8
        font { family: Theme.fontFamily; pixelSize: 10 }
    }

    Column {
        x: 730; spacing: 5
        Row {
            spacing: 4
            FaceMastering2Button {
                face: deck.face; param: "ab"; width: 49; height: 24; textOn: "A/B"
                hint: "A/B: the mix before the console, at the same loudness. For listening: never in a bounce"
            }
            FaceMastering2Button {
                face: deck.face; param: "delta"; width: 49; height: 24; textOn: "DELTA"
                hint: "Delta: only what the console changed. For listening: never in a bounce"
            }
        }
        Text { text: "CHECK"; height: 11; color: deck.ink; opacity: 0.75; font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold } }
        FaceMastering2Choice { face: deck.face; param: "check"; width: 102 }
        Text { text: "QUALITY"; height: 11; color: deck.ink; opacity: 0.75; font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold } }
        FaceMastering2Choice { face: deck.face; param: "quality"; width: 102 }
    }
}
