// SPDX-License-Identifier: GPL-3.0-or-later
//
// The FILE, depth, SAMPLE RATE and DITHER choices of the Bounce window. The
// state stays on the window (`owner`) so a scene, a test and Export Stems
// read one place.
import QtQuick
import Sonora

Column {
    id: block
    required property var owner
    width: parent.width
    spacing: Theme.space2

    component Overline: Text {
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textOverline; letterSpacing: 0.6 }
    }

    Overline { text: "FILE" }
    Row {
        spacing: Theme.space2
        Repeater {
            model: [["bwf", "BWF"], ["wav", "WAV"], ["aiff", "AIFF"], ["flac", "FLAC"]]
            SButton {
                required property var modelData
                objectName: "bounceFile_" + modelData[0]
                text: modelData[1]; implicitWidth: 90
                active: owner.file === modelData[0]
                onClicked: owner.setFile(modelData[0])
            }
        }
    }
    Row {
        spacing: Theme.space2
        Repeater {
            model: [["opus", "Opus"], ["ogg", "Ogg Vorbis"], ["mp3", "MP3"]]
            SButton {
                required property var modelData
                objectName: "bounceFile_" + modelData[0]
                text: modelData[1]; implicitWidth: 90
                active: owner.file === modelData[0]
                onClicked: owner.setFile(modelData[0])
            }
        }
    }
    Row {
        objectName: "bounceBitrate"
        visible: owner.lossy && owner.file !== "mp3"
        spacing: Theme.space2
        Repeater {
            model: [64, 96, 128, 192, 256]
            SButton {
                required property int modelData
                objectName: "bounceKbps_" + modelData
                text: modelData + "k"; implicitWidth: 72
                active: owner.kbps === modelData
                onClicked: owner.kbps = modelData
            }
        }
    }
    // MP3 (ADR-0263): constant bitrate or LAME's variable quality; 320k is
    // the default.
    Row {
        objectName: "bounceMp3Rates"
        visible: owner.file === "mp3"
        spacing: Theme.space2
        Repeater {
            model: [320, 256, 192]
            SButton {
                required property int modelData
                objectName: "bounceMp3Kbps_" + modelData
                text: modelData + "k CBR"; implicitWidth: 72
                active: owner.mp3Vbr < 0 && owner.mp3Kbps === modelData
                onClicked: { owner.mp3Kbps = modelData; owner.mp3Vbr = -1 }
            }
        }
        Repeater {
            model: [0, 2]
            SButton {
                required property int modelData
                objectName: "bounceMp3Vbr_" + modelData
                text: "VBR V" + modelData; implicitWidth: 66
                active: owner.mp3Vbr === modelData
                onClicked: owner.mp3Vbr = modelData
            }
        }
    }
    Row {
        objectName: "bounceDepth"
        visible: !owner.lossy
        spacing: Theme.space2
        SButton {
            objectName: "bounceInt16"
            text: "16-bit"; implicitWidth: 90
            active: owner.bits === 16
            onClicked: owner.bits = 16
        }
        SButton {
            objectName: "bounceInt24"
            text: "24-bit"; implicitWidth: 90
            active: owner.bits === 24
            onClicked: owner.bits = 24
        }
        SButton {
            objectName: "bounceFloat32"
            text: "32-bit float"; implicitWidth: 120
            available: owner.file === "bwf" || owner.file === "wav"
            active: owner.bits === 32
            onClicked: owner.bits = 32
        }
    }
    Text {
        objectName: "bounceFloat32Why"
        visible: !owner.lossy && !(owner.file === "bwf" || owner.file === "wav")
        width: parent.width
        wrapMode: Text.Wrap
        text: "32-bit float is greyed: only Broadcast Wave and WAV hold it. Pick one of those to use it."
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    Text {
        objectName: "bounceFileHelp"
        width: parent.width
        wrapMode: Text.Wrap
        text: owner.file === "bwf"
              ? "Broadcast Wave: a WAV that also says where on the timeline it starts."
              : owner.file === "wav" ? "Plain WAV, no timeline origin."
              : owner.file === "aiff" ? "AIFF, 16 or 24 bits."
              : owner.file === "flac" ? "FLAC, lossless and about half the size; 16 or 24 bits."
              : owner.file === "opus" ? "Opus, compressed for delivery, always 48 kHz. Not for further mixing."
              : owner.file === "mp3" ? "MP3, compressed for delivery, at the session's rate up to 48 kHz; above that the engine refuses it. Not for further mixing."
              : "Ogg Vorbis, compressed for delivery, at the session's rate. Not for further mixing."
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
    }

    Overline { text: "SAMPLE RATE"; visible: !owner.lossy }
    Row {
        visible: !owner.lossy
        spacing: Theme.space2
        Repeater {
            model: [[0, "Session"], [44100, "44.1k"], [48000, "48k"], [88200, "88.2k"], [96000, "96k"]]
            SButton {
                required property var modelData
                objectName: "bounceRate_" + modelData[0]
                text: modelData[1]; implicitWidth: 72
                active: owner.rate === modelData[0]
                onClicked: owner.rate = modelData[0]
            }
        }
    }

    Overline { text: "DITHER"; visible: !owner.lossy }
    Row {
        visible: !owner.lossy
        spacing: Theme.space2
        Repeater {
            model: [["auto", "Auto"], ["none", "Off"], ["tpdf", "TPDF"], ["shaped", "Shaped"]]
            SButton {
                required property var modelData
                objectName: "bounceDither_" + modelData[0]
                text: modelData[1]; implicitWidth: 90
                available: owner.bits !== 32
                active: owner.dither === modelData[0]
                onClicked: owner.dither = modelData[0]
            }
        }
    }
    Text {
        visible: !owner.lossy
        width: parent.width
        wrapMode: Text.Wrap
        text: "Auto adds TPDF dither when the file is 16-bit. Shaped moves the noise up, out of the middle of the spectrum. 32-bit float is never dithered."
        color: Theme.textTertiary
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
    }
}
