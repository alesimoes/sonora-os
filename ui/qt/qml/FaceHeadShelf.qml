// SPDX-License-Identifier: GPL-3.0-or-later
//
// The shelf under every head: what no real one has. The voice list, INPUT,
// GATE, TIGHT, SAG, MIX, OUTPUT, and the cabinet that plays, as words
// (FaceCabRig.plays).
import QtQuick
import Sonora

Item {
    id: shelf
    required property FaceBridge face
    required property var spec
    readonly property var keys: ["voice", "input", "gate", "tight", "sag", "mix", "output"]
    // Where the voice list opens: the amp's whole face, since the shelf is too short.
    property Item popupParent: parent
    readonly property color ink: "#d7d9de"
    readonly property color dim: "#a9a69e"
    readonly property var voiceNames: {
        const found = spec.controls !== undefined ? spec.controls.find(c => c.key === "voice") : undefined
        return found !== undefined ? found.marks : []
    }
    // FaceCabRig.plays: what is heard; null: nothing to name.
    property var plays: null

    // GATE, TIGHT and SAG are the amplifier's: away while it is out.
    readonly property bool headOff: face.now("head_on").step === 0

    objectName: "faceHeadShelf"
    width: 900
    height: 74

    Rectangle {
        x: 18; width: 864; height: 74; radius: 6
        color: "#202226"
    }
    Text {
        x: 30; y: 8; width: 132
        horizontalAlignment: Text.AlignHCenter
        text: "VOICE"
        color: shelf.dim
        font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold }
    }
    FaceHeadPartsVoiceList {
        x: 30; y: 26; width: 132; height: 26
        face: shelf.face
        names: shelf.voiceNames
        popupParent: shelf.popupParent
    }
    Repeater {
        model: [{ key: "input", label: "INPUT" }, { key: "gate", label: "GATE" }, { key: "tight", label: "TIGHT" },
                { key: "sag", label: "SAG" }, { key: "mix", label: "MIX" }, { key: "output", label: "OUTPUT" }]
        FaceHeadPartsKnob {
            required property var modelData
            required property int index
            visible: face.has(param) && !(shelf.headOff && ["gate", "tight", "sag"].indexOf(param) >= 0)
            x: 180 + 85 * (index + 0.5); y: 36
            face: shelf.face
            param: modelData.key
            label: modelData.label
            size: 30
            labelAbove: true
            showValue: true
            labelPx: 9
            room: 78
            ink: shelf.ink
        }
    }
    Column {
        objectName: "faceHeadCabinet"
        visible: shelf.plays !== null
        x: 702; y: 10; width: 170
        spacing: 4
        Text {
            objectName: "faceHeadCabinetState"
            width: parent.width
            elide: Text.ElideRight
            text: shelf.plays === null ? "" : !shelf.plays.on ? "CABINET OFF"
                  : shelf.plays.chosen ? "CHOSEN CABINET" : shelf.plays.sourced ? "USUAL CABINET" : "SUGGESTED CABINET"
            color: shelf.dim
            font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold }
        }
        Text {
            objectName: "faceHeadCabinetName"
            width: parent.width
            elide: Text.ElideRight
            text: shelf.plays === null ? "" : shelf.plays.cabinet.name
            color: shelf.ink
            font { family: Theme.fontFamily; pixelSize: 11; weight: Font.DemiBold }
        }
        Text {
            objectName: "faceHeadCabinetParts"
            width: parent.width
            fontSizeMode: Text.HorizontalFit; minimumPixelSize: 8
            elide: Text.ElideRight
            text: shelf.plays === null ? ""
                  : shelf.plays.on ? (shelf.plays.own ? "the file below the panel"
                                      : shelf.plays.speaker !== null ? shelf.plays.speaker.name + ", " + shelf.plays.micName
                                      : shelf.plays.micName)
                  : shelf.headOff ? "not played" : "load only: " + shelf.plays.load.name
            color: shelf.ink
            font { family: Theme.fontFamily; pixelSize: 10 }
        }
    }
}
