// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Stereo Lock: the faceplate of our per-band balance and correlation
// corrector (plugins/native/stereo_lock), docs/plugins/as-stereo-lock.md.
// A dark slate panel with cream legends and teal pointers: the global strip
// on top (BYPASS, MIX, OUTPUT and the SPEED group), the frequency ribbon with
// its five draggable crossover markers, and six band strips with their
// meters. The spec is drawn at 1200 x 400; the panel is 900 wide like every
// faceplate, so the drawing is scaled to 3/4 as one piece (300 high) inside a 4U (332) panel.
import QtQuick
import Sonora

FacePanel {
    id: lock
    required property FaceBridge face
    property bool bypassed: false
    signal bypassClicked()
    readonly property var covered: ["mix", "output", "threshold", "window", "attack", "release",
                                    "xover1", "xover2", "xover3", "xover4", "xover5"].concat(bandKeys())
    function bandKeys() {
        const out = []
        for (let b = 0; b < 6; ++b)
            for (const w of ["balance", "max", "target", "amount"]) out.push(lockMath.bandKey(b, w))
        return out
    }
    readonly property real art: 0.75

    objectName: "faceplate_stereolock"
    // 4U (the rack framework's 332): the owner asked for a panel taller than 2U (2026-12-19); the 1200 x 400 drawing sits centred in it.
    height: 332
    paintTop: "#2f3a40"
    paintBottom: "#232c31"
    ink: "#efe6c8"
    finish: "brushed"
    screws: []

    StereoLockMath { id: lockMath }

    Item {
        id: sheet
        width: 1200; height: 400
        y: 8
        scale: lock.art
        transformOrigin: Item.TopLeft

        Text {
            x: 48; y: 14; text: "AS Stereo Lock"; color: lock.ink
            font { family: Theme.fontFamily; pixelSize: 18; weight: Font.Bold; letterSpacing: 1 }
        }
        Text {
            x: 48; y: 42; text: "STEREO LOCK"; color: "#b3ab92"
            font { family: Theme.fontFamily; pixelSize: 12; letterSpacing: 2 }
        }
        FaceStereoLockSwitch {
            objectName: "stereoLockBypass"
            face: lock.face
            x: 222; y: 26; width: 100; height: 30
            lit: !lock.bypassed
            textOn: "ON"; textOff: "BYPASSED"; ink: lock.ink
            hint: lock.bypassed ? "Out of circuit (bypassed). Click to put it in" : "In circuit. Click to bypass"
            onFlipped: lock.bypassClicked()
        }
        Text {
            x: 222; y: 66; width: 100; horizontalAlignment: Text.AlignHCenter
            text: "BYPASS"; color: lock.ink
            font { family: Theme.fontFamily; pixelSize: 12; weight: Font.Bold; letterSpacing: 1 }
        }

        // MIX and OUTPUT, then the SPEED group.
        Repeater {
            model: [
                { key: "mix", label: "MIX", cx: 372, size: 40, marks: ["0", "50", "100"] },
                { key: "output", label: "OUTPUT", cx: 452, size: 40, marks: ["-12", "0", "+12"] },
                { key: "attack", label: "ATTACK", cx: 600, size: 36, marks: ["5", "50", "500"] },
                { key: "release", label: "RELEASE", cx: 740, size: 36, marks: ["50", "500", "5000"] },
                { key: "window", label: "WINDOW", cx: 880, size: 36, marks: ["50", "100", "200", "500"] },
                { key: "threshold", label: "THRESHOLD", cx: 1020, size: 36, marks: ["0", "1", "2", "3"] }
            ]
            Item {
                required property var modelData
                FaceKnob {
                    face: lock.face; param: parent.modelData.key
                    size: parent.modelData.size; look: "pointer"; pointerColour: "#3fd0c4"
                    x: parent.modelData.cx - size / 2; y: 38 - size / 2
                    marks: parent.modelData.marks; markPx: 11; markRadius: size / 2 + 8; ink: "#b3ab92"
                }
                Text {
                    x: parent.modelData.cx - width / 2; y: 66
                    text: parent.modelData.label; color: lock.ink
                    font { family: Theme.fontFamily; pixelSize: 12; weight: Font.Bold; letterSpacing: 1 }
                }
                Text {
                    objectName: "stereoLockReadout_" + parent.modelData.key
                    x: parent.modelData.cx - width / 2; y: 81
                    text: lock.face.now(parent.modelData.key).text; color: "#b3ab92"
                    font { family: Theme.fontFamily; pixelSize: 11 }
                }
            }
        }
        Rectangle {
            x: 520; y: 4; width: 636; height: 92; radius: 4
            color: "transparent"; border.color: "#171d21"
        }
        Text {
            x: 528; y: 7; text: "SPEED"; color: "#b3ab92"
            font { family: Theme.fontFamily; pixelSize: 11; letterSpacing: 2 }
        }

        // The frequency axis ribbon: 20 Hz - 20 kHz, log.
        Rectangle {
            objectName: "stereoLockRibbon"
            x: 40; y: 100; width: 1120; height: 32; radius: 3
            color: "#10161a"; border.color: "#27323a"
            Repeater {
                model: [20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000]
                Item {
                    required property int modelData
                    readonly property real gx: lockMath.xOfHz(modelData) - 40
                    Rectangle { x: parent.gx; y: 1; width: 1; height: 30; color: "#27323a" }
                    Text {
                        x: Math.min(parent.gx + 3, 1120 - width - 3); y: 16
                        text: modelData >= 1000 ? (modelData / 1000) + "k" : modelData; color: "#b3ab92"
                        font { family: Theme.fontFamily; pixelSize: 11 }
                    }
                }
            }
        }
        Repeater {
            model: 5
            FaceStereoLockMarker {
                face: lock.face; math: lockMath
                boundaryX: 48 + 184 * (index + 1) - 4
            }
        }
        Repeater {
            model: 6
            FaceStereoLockStrip {
                required property int index
                face: lock.face; math: lockMath; band: index
                x: 48 + 184 * index; y: 146
                bypassed: lock.bypassed; ink: lock.ink
            }
        }
    }
}
