// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS De-Hum: the faceplate of our mains hum remover (plugins/native/dehum),
// docs/design/faceplate-dehum.md. A restoration-bench panel in grey-green: on
// the left the lock lamp (Searching, Locking, Locked from the status meter)
// and the frequency readout in segment lettering; in the middle the comb
// window, 0 to 8 kHz, one bar per bin of the "removed" curve with a tick at
// every n x f0 and the TOP marker, which is dragged; on the right the knobs,
// the MAINS switch and the buttons. LEARN is a momentary button and is
// never kept in the session. Our own name and lettering.
import QtQuick
import Sonora

FacePanel {
    id: hum
    required property FaceBridge face
    property bool bypassed: false
    signal bypassClicked()
    readonly property var covered: ["mains", "top", "depth", "width", "adapt", "taper", "mode", "hold", "learn", "listen"]

    readonly property var f0m: face.meterValues["f0"]
    readonly property var stm: face.meterValues["status"]
    readonly property var hm: face.meterValues["harmonics"]
    readonly property bool valid: f0m !== undefined && f0m.valid === true
    readonly property real f0: valid ? f0m.value : 0
    // 0 searching, 1 locking, 2 locked.
    readonly property int status: stm !== undefined && stm.valid === true ? Math.round(stm.value) : 0
    readonly property var comb: face.inserts !== null && face.inserts.panelCurveData["removed"] !== undefined
                                ? face.inserts.panelCurveData["removed"] : []
    // The reach of Notch is its first 32 harmonics: TOP is drawn clamped to it.
    readonly property bool notch: face.now("mode").step === 1
    readonly property real topHz: 1000 * Math.pow(8, face.now("top").position)
    readonly property real reachHz: notch && f0 > 1 ? Math.min(topHz, 32 * f0) : topHz
    readonly property real winX: 250
    readonly property real winW: 330

    objectName: "faceplate_dehum"
    height: 166
    paintTop: "#4a564f"
    paintBottom: "#3a4540"
    ink: "#e6ece8"
    finish: "paint"
    screws: [[43, 14], [43, 152], [876, 14], [876, 152]]

    Text {
        x: 66; y: 14; text: "AS De-Hum"; color: hum.ink
        font { family: Theme.fontFamily; pixelSize: 15; weight: Font.Bold; letterSpacing: 1.4 }
    }
    Text {
        x: 66; y: 36; text: "HUM REMOVER"; color: hum.ink
        font { family: Theme.fontFamily; pixelSize: 9; letterSpacing: 2.4 }
    }
    // The lock lamp.
    Rectangle {
        objectName: "dehumLamp"
        x: 68; y: 66; width: 20; height: 20; radius: 10
        color: hum.status === 2 ? "#5be37a" : hum.status === 1 ? "#f0c24a" : "#5a2220"
        border.color: "#1c2220"; border.width: 2
    }
    Text {
        x: 96; y: 69; color: hum.ink
        text: hum.status === 2 ? "LOCKED" : hum.status === 1 ? "LOCKING" : "SEARCHING"
        font { family: Theme.fontFamily; pixelSize: 10; letterSpacing: 1.6 }
    }
    // The readout: segment-style digits on a dark window.
    Rectangle {
        x: 66; y: 98; width: 150; height: 44; color: "#101512"; radius: 3; border.color: "#1c2220"
        Text {
            objectName: "dehumReadout"
            anchors.centerIn: parent
            text: hum.valid && hum.f0 > 1 ? hum.f0.toFixed(3) + " Hz" : "--.--- Hz"
            color: hum.status === 2 ? "#7df59a" : "#6a7a70"
            font { family: "monospace"; pixelSize: 22; weight: Font.Bold; letterSpacing: 1 }
        }
    }

    // The comb window.
    Rectangle {
        x: hum.winX; y: 14; width: hum.winW; height: 128; color: "#101512"; radius: 3; border.color: "#1c2220"
        clip: true
        Repeater {
            model: hum.comb.length
            Rectangle {
                required property int index
                readonly property real v: Math.max(0, Math.min(1, (hum.comb[index] + 100) / 100))
                x: index * (hum.winW / 128); width: Math.max(1, hum.winW / 128 - 1)
                height: v * 110; y: 124 - height
                color: "#5fd07c"; opacity: 0.85
            }
        }
        // A tick at every harmonic n x f0, up to 8 kHz.
        Repeater {
            model: hum.f0 > 20 ? Math.min(164, Math.floor(8000 / hum.f0)) : 0
            Rectangle {
                required property int index
                x: (index + 1) * hum.f0 / 8000 * hum.winW; y: 124; width: 1; height: 4
                color: "#9fb3a8"
            }
        }
        // TOP, drawn at the reach Notch has; dragged anywhere in the window.
        Rectangle {
            objectName: "dehumTop"
            x: hum.reachHz / 8000 * hum.winW - 1; y: 0; width: 2; height: parent.height
            color: hum.notch && hum.reachHz < hum.topHz ? "#f0c24a" : "#ffffff"; opacity: 0.8
        }
        MouseArea {
            anchors.fill: parent
            function set(mx) {
                const hz = Math.max(1000, Math.min(8000, mx / hum.winW * 8000))
                hum.face.move("top", Math.log(hz / 1000) / Math.log(8))
            }
            preventStealing: true   // the panel scrolls under it
            onPressed: (m) => { hum.face.begin(); set(m.x) }
            onPositionChanged: (m) => { if (pressed) set(m.x) }
            onReleased: hum.face.end()
        }
    }
    Text {
        x: hum.winX; y: 146; text: "0"; color: hum.ink
        font { family: Theme.fontFamily; pixelSize: 9 }
    }
    Text {
        x: hum.winX + hum.winW - width; y: 146; text: "8 kHz   TOP"; color: hum.ink
        font { family: Theme.fontFamily; pixelSize: 9; letterSpacing: 1.2 }
    }

    // Knobs.
    Repeater {
        model: [["depth", "DEPTH", 650, ["0", "30", "60"]], ["width", "WIDTH", 706, []],
                ["adapt", "ADAPT", 762, []], ["taper", "TAPER", 818, []]]
        Item {
            required property var modelData
            FaceKnob {
                face: hum.face; param: modelData[0]
                x: modelData[2] - size / 2; y: 38 - size / 2
                look: "knurled"; size: 40
                marks: modelData[3]; markPx: 8; markRadius: 27; anchored: true; ink: hum.ink
            }
            Text {
                x: modelData[2] - width / 2; y: 68; text: modelData[1]; color: hum.ink
                font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold; letterSpacing: 1.6 }
            }
        }
    }
    FaceSelector {
        face: hum.face; param: "mains"
        x: 630 - size / 2; y: 120 - size / 2; size: 36
        marks: ["AUTO", "50", "60"]; spread: 100; radial: true; ink: hum.ink; markPx: 8
    }
    Text {
        x: 630 - width / 2; y: 146; text: "MAINS"; color: hum.ink
        font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold; letterSpacing: 1.6 }
    }
    // Small levers: the full-size ones are taller than this 2U panel, so their names ran off its edge.
    FaceToggle { face: hum.face; param: "mode"; mini: true; x: 692 - width / 2; y: 80; upLabel: "NOTCH"; downLabel: "TRACK"; ink: hum.ink; labelPx: 8 }
    FaceToggle { face: hum.face; param: "hold"; mini: true; x: 744 - width / 2; y: 91; downLabel: "HOLD"; ink: hum.ink; labelPx: 9 }
    FaceToggle { face: hum.face; param: "listen"; mini: true; x: 787 - width / 2; y: 91; downLabel: "LISTEN"; ink: hum.ink; labelPx: 9 }
    // LEARN: held for as long as it is pressed; the processor starts three
    // seconds of fast learning on the press and the value is not saved.
    Rectangle {
        objectName: "dehumLearn"
        x: 810; y: 112; width: 28; height: 22; radius: 3
        color: learnArea.pressed ? "#f0c24a" : "#2c3531"; border.color: "#1c2220"
        Text { anchors.centerIn: parent; text: "LEARN"; color: learnArea.pressed ? "#26282a" : hum.ink
               font { family: Theme.fontFamily; pixelSize: 8; weight: Font.Bold } }
        MouseArea {
            id: learnArea
            anchors.fill: parent
            onPressed: hum.face.pick("learn", 1)
            onReleased: hum.face.pick("learn", 0)
        }
    }
    FaceToggle {
        objectName: "facePower"; face: hum.face
        mini: true; x: 862 - width / 2; y: 68; up: hum.bypassed; downLabel: "BYPASS"; ink: hum.ink; labelPx: 8
        hint: hum.bypassed ? "Bypassed. Click to process" : "Processing. Click to bypass"
        onFlipped: hum.bypassClicked()
    }
}
