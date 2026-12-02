// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS-2A: the faceplate of our optical levelling amplifier built on the
// owner's circuit (plugins/native/as2a), after the spec in
// docs/plugins/faceplates/as-2a.md. A 2U brushed silver panel: the MODE and
// METER bat toggles and the GAIN knob on the left, the backlit VU in the
// centre, the PEAK REDUCTION knob on the right, the pilot lamp over the
// HP SC toggle (the lamp is also the bypass), our own AS badge, and under the
// panel a collapsible service strip for what the hardware does not have
// (stereo link, mix, external key; quality is the title strip's). Everything
// is QML shapes, gradients and Canvas, drawn from scratch: no image, no
// maker's name or mark. The controls are the plug-in's parameters
// (FaceBridge); METER is a parameter that only changes what the needle
// shows; the lamp is the insert's bypass.
import QtQuick
import Sonora

Item {
    id: as2a
    required property FaceBridge face
    property bool bypassed: false
    signal bypassClicked()
    // Every parameter this faceplate carries: the generic panel lists the rest.
    readonly property var covered: ["gain", "peak_reduction", "mode", "meter_mode", "sc_hp", "link", "mix",
                                    "external_sc", "quality"]
    property bool serviceOpen: true
    // 0 gain reduction, 1 output level, as the METER toggle says.
    readonly property int meterView: face.now("meter_mode").step === 1 ? 1 : 0
    readonly property color ink: "#24262a"
    readonly property color inkSoft: "#5b5f64"
    // The 7 px captions go below 0.8 of the design size; the numerals stay.
    readonly property bool captions: face.drawScale >= 0.8

    // What the meters say; the lamp value is the plug-in's, or, until it
    // publishes one, 80 % rising to 100 % at 10 dB of reduction.
    readonly property var gr: face.meter("gain_reduction")
    readonly property var out: face.meter("output")
    readonly property var lampMeter: face.meter("other")
    readonly property real lampLevel: lampMeter.valid === true ? lampMeter.value
                                      : 0.8 + 0.2 * Math.min(1, Math.max(0, gr.valid === true ? gr.value : 0) / 10)

    objectName: "faceplate_as2a"
    width: 900
    height: 166 + 14 + (serviceOpen ? 40 : 0)

    FacePanel {
        id: panel
        objectName: "faceplate_as2a_panel"
        height: 166
        paintTop: "#d9dbdc"
        paintBottom: "#c3c6c8"
        ink: as2a.ink
        finish: "brushed"
        screws: [[43, 14], [43, 152], [857, 14], [857, 152]]

        // The bevel: a light line on top, a dark one underneath.
        Rectangle { x: 0; y: 0; width: parent.width; height: 1; color: "#8cffffff" }
        Rectangle { x: 0; y: parent.height - 1; width: parent.width; height: 1; color: "#30000000" }

        Text {
            x: 36; y: 8
            text: "AS-2A"; color: as2a.ink
            font { family: Theme.fontFamily; pixelSize: 10; weight: Font.Bold; letterSpacing: 1.6 }
        }
        Text {
            x: 84; y: 9
            text: "OPTO LEVELLER"; color: as2a.ink
            font { family: Theme.fontFamily; pixelSize: 8; letterSpacing: 2.4 }
        }
        // The engraved box round the controls; the badge stands outside it.
        Rectangle { x: 60; y: 26; width: 746; height: 124; radius: 3; color: "transparent"; border.color: "#8d9093" }

        FaceAs2aToggle {
            face: as2a.face; param: "mode"
            x: 117 - 22; y: 83 - 52
            label: "MODE"; upLabel: "LIMIT"; downLabel: "COMP"
            ink: as2a.ink; inkSoft: as2a.inkSoft; captions: as2a.captions
        }
        FaceAs2aToggle {
            face: as2a.face; param: "meter_mode"
            x: 180 - 22; y: 83 - 52
            label: "METER"; upLabel: "OUT"; downLabel: "GR"
            ink: as2a.ink; inkSoft: as2a.inkSoft; captions: as2a.captions
        }
        FaceAs2aKnob {
            face: as2a.face; param: "gain"
            x: 252 - 65; y: 80 - 65
            label: "GAIN"
            numerals: ["-12", "-6", "0", "6", "12", "18", "24"]
            ticks: 13; majorEvery: 2; zeroTick: 4
            ink: as2a.ink; inkSoft: as2a.inkSoft
        }

        FaceAs2aMeter {
            id: meter
            x: 450 - 81; y: 76 - 52
            valid: as2a.meterView === 0 ? as2a.gr.valid === true : as2a.out.valid === true
            bypassed: as2a.bypassed
            mode: as2a.meterView
            grDb: as2a.gr.valid === true ? as2a.gr.value : 0
            outDbfs: as2a.out.valid === true ? as2a.out.value : -60
            lamp: lamp.brightness
        }

        FaceAs2aKnob {
            face: as2a.face; param: "peak_reduction"
            x: 648 - 65; y: 80 - 65
            label: "PEAK REDUCTION"
            numerals: ["0", "2", "4", "6", "8", "10"]
            ticks: 11; majorEvery: 2
            ink: as2a.ink; inkSoft: as2a.inkSoft
        }

        // Declared before the lamp so the lamp, which sits over its caption, wins the click.
        FaceAs2aToggle {
            face: as2a.face; param: "sc_hp"
            x: 788 - 22; y: 100 - 52
            label: "HP SC"; upLabel: "150"; downLabel: "OFF"
            ink: as2a.ink; inkSoft: as2a.inkSoft; captions: as2a.captions
        }
        FaceAs2aLamp {
            id: lamp
            x: 788 - 20; y: 52 - 20
            bypassed: as2a.bypassed
            level: as2a.lampLevel
            onClicked: as2a.bypassClicked()
        }
        FaceAs2aBadge {
            x: 837 - 23; y: 83 - 23
            ink: as2a.ink
        }
    }

    // The service strip: a regular row under the panel, folded by its tab.
    Item {
        id: strip
        objectName: "as2aService"
        y: 166
        width: parent.width
        height: 14 + (as2a.serviceOpen ? 40 : 0)

        Rectangle {
            visible: as2a.serviceOpen
            y: 14; width: parent.width; height: 40
            color: "#b9bcbf"
            border.color: "#8d9093"
        }
        Rectangle {
            id: tab
            objectName: "as2aServiceTab"
            x: 26; width: 96; height: 14
            color: "#c3c6c8"
            border.color: "#8d9093"
            activeFocusOnTab: true
            Accessible.role: Accessible.Button
            Accessible.name: "Service"
            Accessible.description: as2a.serviceOpen ? "Open. Click to fold" : "Folded. Click to open"
            Accessible.onPressAction: as2a.serviceOpen = !as2a.serviceOpen
            Text {
                anchors.centerIn: parent
                text: (as2a.serviceOpen ? "- " : "+ ") + "SERVICE"
                color: as2a.ink
                font { family: Theme.fontFamily; pixelSize: 8; letterSpacing: 1.6 }
            }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: as2a.serviceOpen = !as2a.serviceOpen
            }
            Keys.onPressed: (e) => {
                if (e.key === Qt.Key_Space || e.key === Qt.Key_Return || e.key === Qt.Key_Enter) {
                    as2a.serviceOpen = !as2a.serviceOpen
                    e.accepted = true
                }
            }
        }
        Row {
            visible: as2a.serviceOpen
            x: 60; y: 14 + 9
            spacing: 28
            FaceAs2aPill { face: as2a.face; param: "link"; label: "STEREO LINK"; ink: as2a.ink }
            FaceAs2aPill { face: as2a.face; param: "external_sc"; label: "EXT KEY"; ink: as2a.ink }
        }
        Item {
            visible: as2a.serviceOpen
            x: 330; y: 14
            width: 200; height: 40
            FaceKnob {
                face: as2a.face; param: "mix"
                x: 30 - size / 2; y: 20 - size / 2
                look: "mini"; size: 24; ticks: false
            }
            Text {
                x: 52; anchors.verticalCenter: parent.verticalCenter
                text: "MIX"; color: as2a.ink
                font { family: Theme.fontFamily; pixelSize: 8; letterSpacing: 1.4 }
            }
        }
    }
}
