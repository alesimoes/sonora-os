// SPDX-License-Identifier: GPL-3.0-or-later
//
// The FILE, BIT DEPTH, SAMPLE RATE and DITHER drop-downs of the Bounce window. The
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
    BounceChoice {
        objectName: "bounceFileFormat"
        key: "bounceFile"
        owner: block.owner
        options: [["bwf", "BWF"], ["wav", "WAV"], ["aiff", "AIFF"], ["flac", "FLAC"],
                  ["opus", "Opus"], ["ogg", "Ogg Vorbis"], ["mp3", "MP3"]]
                 .map(f => ({ value: f[0], label: f[1], name: "bounceFile_" + f[0] }))
        value: owner.file
        onChosen: (v) => owner.setFile(v)
    }
    BounceChoice {
        objectName: "bounceBitrate"
        key: "bounceKbps"
        owner: block.owner
        visible: owner.lossy && owner.file !== "mp3"
        options: [64, 96, 128, 192, 256]
                 .map(k => ({ value: k, label: k + "k", name: "bounceKbps_" + k }))
        value: owner.kbps
        onChosen: (v) => owner.kbps = v
    }
    // MP3 (ADR-0263): constant bitrate or LAME's variable quality; 320k is
    // the default.
    BounceChoice {
        objectName: "bounceMp3Rates"
        key: "bounceMp3"
        owner: block.owner
        visible: owner.file === "mp3"
        options: [320, 256, 192]
                 .map(k => ({ value: "cbr" + k, label: k + "k CBR", name: "bounceMp3Kbps_" + k }))
                 .concat([0, 2].map(q => ({ value: "vbr" + q, label: "VBR V" + q, name: "bounceMp3Vbr_" + q })))
        value: owner.mp3Vbr < 0 ? "cbr" + owner.mp3Kbps : "vbr" + owner.mp3Vbr
        onChosen: (v) => {
            const n = Number(v.slice(3))
            if (v.startsWith("cbr")) { owner.mp3Kbps = n; owner.mp3Vbr = -1 }
            else owner.mp3Vbr = n
        }
    }
    Overline { text: "BIT DEPTH"; visible: !owner.lossy }
    BounceChoice {
        objectName: "bounceDepth"
        key: "bounceDepth"
        owner: block.owner
        visible: !owner.lossy
        readonly property bool floatAllowed: block.owner.file === "bwf" || block.owner.file === "wav"
        options: [
            { value: 16, label: "16-bit", name: "bounceInt16" },
            { value: 24, label: "24-bit", name: "bounceInt24" },
            { value: 32, label: "32-bit float", name: "bounceFloat32", available: floatAllowed }
        ]
        value: owner.bits
        // A depth the file cannot hold is never taken: setFile() keeps it so.
        onChosen: (v) => { if (v !== 32 || floatAllowed) owner.bits = v }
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
    BounceChoice {
        objectName: "bounceSampleRate"
        key: "bounceRate"
        owner: block.owner
        visible: !owner.lossy
        options: [[0, "Session"], [44100, "44.1k"], [48000, "48k"], [88200, "88.2k"], [96000, "96k"]]
                 .map(r => ({ value: r[0], label: r[1], name: "bounceRate_" + r[0] }))
        value: owner.rate
        onChosen: (v) => owner.rate = v
    }

    Overline { text: "DITHER"; visible: !owner.lossy }
    BounceChoice {
        objectName: "bounceDitherChoice"
        key: "bounceDither"
        owner: block.owner
        visible: !owner.lossy
        enabled: owner.bits !== 32
        options: [["auto", "Auto"], ["none", "Off"], ["tpdf", "TPDF"], ["shaped", "Shaped"]]
                 .map(d => ({ value: d[0], label: d[1], name: "bounceDither_" + d[0],
                              available: owner.bits !== 32 }))
        value: owner.dither
        onChosen: (v) => owner.dither = v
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
