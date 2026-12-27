// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Stereo Lock: the faceplate of our per-band balance and correlation
// corrector (plugins/native/stereo_lock), docs/plugins/as-stereo-lock.md.
// A dark slate panel with cream legends and teal pointers: the global strip
// on top, the frequency ribbon with its five draggable crossover markers, six
// band strips with their meters, and the controls of the band picked. The
// drawing is 1200 x 532, scaled to 3/4 as one piece inside a 900 wide, 5U
// (415) panel. An insert on the old law (ADR-0388) shows the controls that
// law reads and the button that converts it.
import QtQuick
import Sonora

FacePanel {
    id: lock
    required property FaceBridge face
    property bool bypassed: false
    signal bypassClicked()
    readonly property var covered: lockMath.keys()
    readonly property bool oldLaw: face.now("law").step !== 1
    readonly property var names: ["LOW", "LOW MID", "MID", "UPPER MID", "PRESENCE", "AIR"]
    function hzAt(marker) { return lockMath.hzOfPosition(face.now(lockMath.xoverKey(marker)).position) }
    function rangeOf(band) { return lockMath.rangeText(band === 0 ? 20 : hzAt(band - 1), band === 5 ? 20000 : hzAt(band)) }
    property int selected: 1
    property bool linked: false
    readonly property real art: 0.75

    objectName: "faceplate_stereolock"
    height: 415
    paintTop: "#2f3a40"
    paintBottom: "#232c31"
    ink: "#efe6c8"
    finish: "brushed"
    screws: []

    StereoLockMath { id: lockMath }
    // LINK BANDS: a band control moves with the same control of the others.
    // The bridge outlives this panel (FaceplateView), so it is handed back.
    onLinkedChanged: face.companions = linked ? function (key) { return lockMath.otherBands(key) } : null
    Component.onDestruction: face.companions = null

    Item {
        id: sheet
        width: 1200; height: 532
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

        Repeater {
            model: [
                { key: "mix", label: "MIX", cx: 372, marks: ["0", "50", "100"], law: 2 },
                { key: "output", label: "OUTPUT", cx: 452, marks: ["-12", "0", "+12"], law: 2 },
                { key: "strength", label: "STRENGTH", cx: 580, marks: ["0", "50", "100"], law: 1 },
                { key: "attack", label: "ATTACK", cx: 560, marks: ["5", "50", "500"], law: 0 },
                { key: "release", label: "RELEASE", cx: 640, marks: ["50", "500", "5k"], law: 0 },
                { key: "threshold", label: "IGNORE BELOW", cx: 740, marks: ["0", "1", "2", "3"], law: 2 },
                { key: "window", label: "LISTEN TIME", cx: 850, marks: ["50", "160", "500"], law: 2 }
            ]
            FaceStereoLockKnob {
                required property var modelData
                face: lock.face; param: modelData.key; label: modelData.label
                cx: modelData.cx; y: 18; marks: modelData.marks; ink: lock.ink
                // 2: read by both laws.
                visible: modelData.law === 2 || (modelData.law === 0) === lock.oldLaw
            }
        }
        Rectangle {
            x: 504; y: 4; width: 404; height: 92; radius: 4
            color: "transparent"; border.color: "#171d21"
        }
        FaceStereoLockChoice {
            face: lock.face; param: "monitor"
            x: 914; y: 29; width: 244
            words: ["STEREO", "MID", "SIDE", "REMOVED"]; ink: lock.ink
        }
        Text {
            x: 914; y: 66; width: 244; horizontalAlignment: Text.AlignHCenter
            text: "MONITOR"; color: lock.ink
            font { family: Theme.fontFamily; pixelSize: 12; weight: Font.Bold; letterSpacing: 1 }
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
                name: lock.names[index]; range: lock.rangeOf(index)
                oldLaw: lock.oldLaw
                selected: lock.selected === index
                onPicked: lock.selected = index
            }
        }
        FaceStereoLockEditor {
            face: lock.face; math: lockMath; band: lock.selected
            x: 48; y: 390
            title: lock.names[lock.selected] + "\n" + lock.rangeOf(lock.selected)
            oldLaw: lock.oldLaw; linked: lock.linked; ink: lock.ink
            onLinkClicked: lock.linked = !lock.linked
        }
    }
}
