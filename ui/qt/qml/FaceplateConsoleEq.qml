// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Console EQ (plugins/native/console_eq, ADR-0405): a vertical console
// module, 330 x 544 design pixels, with its response drawer to the right
// (762 x 544 with it). Slate paint, a red drive cap, grey gain caps on
// stepped frequency rings, the Q of every band and of the high pass beside
// them. All positions are fixed design pixels so nothing can run into
// anything else at any scale.
import QtQuick
import Sonora

Item {
    id: eq
    required property FaceBridge face
    property bool bypassed: false
    property bool curveShown: true
    signal bypassClicked()
    readonly property ConsoleSkin skin: faceSkin
    readonly property var covered: ["drive", "high_freq", "high_q", "high_bell", "high_gain", "mid_freq", "mid_gain",
        "mid_q", "low_q", "low_bell", "low_freq", "low_gain", "hpf_freq", "hpf_q", "eq_in", "phase", "output"]
    readonly property int designWidth: curveShown ? 762 : 330
    readonly property int designHeight: 544

    objectName: "faceplate_consoleeq"
    width: designWidth
    height: designHeight

    ConsoleSkin {
        id: faceSkin
        modern: eq.face.inserts !== null && eq.face.inserts.consoleModern
    }

    component Word: Text {
        required property ConsoleSkin skin
        color: skin.ink
        font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold; letterSpacing: 0.6 }
    }
    // A word centred on (cx, y).
    component Centred: Word {
        property real cx: 0
        x: cx - width / 2
    }
    // An inline component cannot see this file's ids: each use passes `face`.
    component Q: FaceKnob {
        look: "cap"
        size: 32
        invert: true
        anchored: true
        marks: ["2.5", "0.5"]
        markRadius: 24
        markPx: 9
    }

    FacePanel {
        id: module
        width: 330; height: 544
        ears: false
        paintTop: faceSkin.eqTop
        paintBottom: faceSkin.eqBottom
        ink: faceSkin.ink
        finish: "grain"
        screws: [[12, 12], [318, 12], [12, 532], [318, 532]]

        Centred { skin: eq.skin; cx: 165; y: 6; text: "AS Console EQ"; font.pixelSize: 15 }
        Centred { skin: eq.skin; cx: 165; y: 26; text: "THREE BAND MODULE"; font.pixelSize: 8; font.letterSpacing: 1.2 }
        FaceLitButton {
            face: eq.face
            x: 266; y: 8; width: 40; height: 24
            text: "CURVE"
            hostId: "curve"
            lit: eq.curveShown
            hint: "Show or hide the response window"
            onClicked: eq.curveShown = !eq.curveShown
        }
        Repeater {
            model: [112, 226, 340, 454]
            Rectangle {
                required property var modelData
                x: 16; y: modelData; width: 298; height: 1
                color: faceSkin.rule
            }
        }

        // Drive and output.
        FaceKnob {
            face: eq.face
            param: "drive"
            look: "cap"; capColour: faceSkin.capDrive
            x: 70 - width / 2; y: 78 - height / 2
            size: 44
            anchored: true
            marks: ["-20", "-10", "0", "+10"]
            markRadius: 30
            markPx: 9
            ink: faceSkin.ink
        }
        Centred { skin: eq.skin; cx: 140; y: 66; text: "DRIVE" }
        Centred { skin: eq.skin; cx: 140; y: 80; text: eq.face.shownText("drive"); font.weight: Font.Normal }
        FaceKnob {
            face: eq.face
            param: "output"
            look: "cap"; capColour: faceSkin.capGrey
            x: 232 - width / 2; y: 80 - height / 2
            size: 40
            anchored: true
            marks: ["-18", "0", "+18"]
            markRadius: 28
            markPx: 9
            ink: faceSkin.ink
        }
        Centred { skin: eq.skin; cx: 298; y: 66; text: "OUTPUT" }
        Centred { skin: eq.skin; cx: 298; y: 80; text: eq.face.shownText("output"); font.weight: Font.Normal }

        // The three bands: a frequency ring with its gain, Q, and BELL.
        Repeater {
            model: [
                { top: 112, name: "HIGH", unit: "kHz", ring: "high_freq", gain: "high_gain", q: "high_q",
                  bell: "high_bell", marks: ["8", "10", "12", "16"] },
                { top: 226, name: "MID", unit: "kHz", ring: "mid_freq", gain: "mid_gain", q: "mid_q", bell: "",
                  marks: ["OFF", ".36", ".7", "1.6", "3.2", "4.8", "7.2"] },
                { top: 340, name: "LOW", unit: "Hz", ring: "low_freq", gain: "low_gain", q: "low_q", bell: "low_bell",
                  marks: ["OFF", "35", "60", "110", "220"] }
            ]
            Item {
                id: band
                required property var modelData
                readonly property int cy: 62
                y: modelData.top
                width: 330; height: 114
                FaceDualKnob {
                    face: eq.face
                    ringParam: band.modelData.ring
                    gainParam: band.modelData.gain
                    ringMarks: band.modelData.marks
                    x: 96 - width / 2; y: band.cy - height / 2
                    size: 80
                    gainSize: 46
                    markRadius: 48
                    markPx: 10
                    capColour: eq.skin.capGrey
                    ink: eq.skin.ink
                    accent: eq.skin.accent
                }
                Centred { skin: eq.skin; cx: 96; y: band.cy + 41; text: "- gain +"; font.weight: Font.Normal }
                Centred { skin: eq.skin; cx: 214; y: 8; text: band.modelData.name; font.pixelSize: 11 }
                Centred { skin: eq.skin; cx: 214; y: 22; text: band.modelData.unit; font.weight: Font.Normal }
                Q {
                    face: eq.face
                    param: band.modelData.q
                    capColour: eq.skin.capGrey
                    ink: eq.skin.ink
                    x: 214 - width / 2; y: band.cy + 12 - height / 2
                }
                Centred { skin: eq.skin; cx: 214; y: band.cy + 40; text: "Q" }
                FaceLitButton {
                    face: eq.face
                    param: band.modelData.bell
                    visible: band.modelData.bell !== "" && eq.face.has(band.modelData.bell)
                    x: 262; y: band.cy - 1; width: 44; height: 26
                    text: "BELL"
                }
            }
        }

        // The high pass and the module's switches.
        FaceKnob {
            face: eq.face
            param: "hpf_freq"
            look: "cap"; capColour: faceSkin.capHpf
            x: 58 - width / 2; y: 500 - height / 2
            size: 34
            anchored: true
            marks: ["OFF", "50", "80", "160", "300"]
            markRadius: 25
            markPx: 9
            ink: faceSkin.ink
        }
        Centred { skin: eq.skin; cx: 58; y: 527; text: "HIGH PASS Hz" }
        Q {
            face: eq.face
            param: "hpf_q"
            capColour: faceSkin.capHpf
            ink: faceSkin.ink
            size: 28
            markRadius: 22
            x: 134 - width / 2; y: 500 - height / 2
        }
        Centred { skin: eq.skin; cx: 134; y: 527; text: "HP Q " + eq.face.shownText("hpf_q") }
        FaceLitButton {
            face: eq.face; param: "eq_in"
            x: 180; y: 486; width: 40; height: 26
            text: "EQ"
        }
        FaceLitButton {
            face: eq.face; param: "phase"
            x: 224; y: 486; width: 40; height: 26
            text: "PHASE"
        }
        FaceLitButton {
            face: eq.face
            hostId: "in"
            x: 268; y: 486; width: 36; height: 26
            text: "IN"
            lamp: "#f0524f"
            lit: !eq.bypassed
            hint: "The unit in circuit (bypass)"
            onClicked: eq.bypassClicked()
        }
        Centred { skin: eq.skin; cx: 242; y: 520; text: "18 dB/oct filter"; font.weight: Font.Normal; font.pixelSize: 8 }
    }

    FaceConsoleResponse {
        skin: eq.skin
        visible: eq.curveShown
        x: 342
        face: eq.face
        bypassed: eq.bypassed
    }
}
