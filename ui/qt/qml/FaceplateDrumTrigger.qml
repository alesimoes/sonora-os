// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Drum Trigger: the faceplate of our kick and snare replacer
// (plugins/native/drumtrigger), docs/design/drum-trigger.md. A matte charcoal
// rack module: the kit on top, then the hit strip, which leads; under it the
// detector and the key, the sample and its timing, and what is listened to
// beside the mix. Our own name and lettering.
import QtQuick
import Sonora

FacePanel {
    id: unit
    required property FaceBridge face
    property bool bypassed: false
    property bool kitMakerAvailable: false
    signal bypassClicked()
    signal kitMakerClicked()
    readonly property var covered: ["drum", "threshold", "reject", "retrigger", "key_mode", "dynamics", "ref_level",
                                    "mix", "offset", "polarity", "tune", "length", "level", "timing", "listen"]
    readonly property int designWidth: 616
    readonly property int designHeight: 470

    readonly property var offsetMeter: face.meterValues["suggest_offset"]
    readonly property var polarityMeter: face.meterValues["suggest_polarity"]
    readonly property bool canAlign: strip.triggered >= 8 && offsetMeter !== undefined && offsetMeter.valid === true
                                     && polarityMeter !== undefined && polarityMeter.valid === true
    readonly property int keyMode: face.now("key_mode").step
    // A key bus is chosen on the insert (ADR-0058).
    readonly property bool keyed: {
        if (face.inserts === null || face.inserts.panelSlotInfo === undefined) return false
        const choices = face.inserts.keyChoices(face.inserts.panelTrack, face.inserts.panelSlot)
        for (let i = 0; i < choices.length; ++i)
            if (choices[i].current && String(choices[i].bus) !== "0" && String(choices[i].bus) !== "") return true
        return false
    }
    // Without a kit the sample's controls act on nothing.
    readonly property real sampleDim: kitRow.noKit || kitRow.missingDrum ? 0.45 : 1

    function acceptProposal() {
        const p = strip.ghost
        if (p === null) return
        face.begin()
        face.move("threshold", (p.threshold + 60) / 60)
        face.move("ref_level", (p.reference + 40) / 40)
        face.end()
        strip.ghost = null
    }
    function align() {
        face.begin()
        face.move("offset", (Math.max(-5, Math.min(5, offsetMeter.value)) + 5) / 10)
        face.move("polarity", polarityMeter.value < 0 ? 1 : 0)
        face.end()
    }

    objectName: "faceplate_drumtrigger"
    width: designWidth
    height: designHeight
    ears: false
    paintTop: "#35383b"
    paintBottom: "#26282a"
    ink: "#d9dcde"
    finish: "grain"
    screws: [[8, 8], [608, 8], [8, 462], [608, 462]]

    component Caption: Text {
        color: unit.ink
        font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold; letterSpacing: 1.4 }
    }
    // A knob with its name and its value under it; (cx, cy) is its centre.
    component Labelled: Item {
        id: labelled
        property string param
        property string label
        property real cx
        property real cy
        x: cx - 30
        y: cy - 20
        width: 60
        height: 68
        FaceKnob {
            face: unit.face; param: labelled.param
            x: 10; look: "knurled"; size: 40
        }
        Caption { anchors.horizontalCenter: parent.horizontalCenter; y: 45; text: labelled.label }
        Text {
            objectName: "drumValue_" + labelled.param
            anchors.horizontalCenter: parent.horizontalCenter
            y: 57
            text: unit.face.shownText(labelled.param)
            color: "#aeb4b7"
            font { family: Theme.fontFamily; pixelSize: 9; features: { "tnum": 1 } }
        }
    }
    component PanelButton: Rectangle {
        id: button
        property string label
        property string hint
        property bool usable: true
        signal clicked()
        height: 22; radius: 3
        color: area.pressed && usable ? "#4a4f53" : "#1d1f21"
        border.color: "#0b0c0d"
        opacity: usable ? 1 : 0.45
        Accessible.role: Accessible.Button
        Accessible.name: label
        Accessible.description: hint
        Text {
            anchors.centerIn: parent
            text: button.label; color: unit.ink
            font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold }
        }
        MouseArea {
            id: area
            anchors.fill: parent
            hoverEnabled: true
            onClicked: if (button.usable) button.clicked()
        }
        Tip {
            scale: 1 / unit.face.drawScale
            transformOrigin: Item.Top
            text: button.hint
            shown: area.containsMouse
            delay: 500
        }
    }

    // Name, drum, lamp, bypass.
    Text {
        x: 20; y: 13; text: "AS Drum Trigger"; color: unit.ink
        font { family: Theme.fontFamily; pixelSize: 15; weight: Font.Bold; letterSpacing: 1.2 }
    }
    FaceDrumSegments { face: unit.face; param: "drum"; x: 214; y: 11; labels: ["KICK", "SNARE"]; segmentWidth: 62 }
    Rectangle {
        id: lamp
        property bool lit: false
        objectName: "drumHitLamp"
        x: 470; y: 15; width: 14; height: 14; radius: 7
        color: lit ? "#5be37a" : "#1c3a25"
        border.color: "#0b0c0d"; border.width: 2
        Timer { id: lampOff; interval: 150; onTriggered: lamp.lit = false }
    }
    Caption { x: 490; y: 17; text: "HIT" }
    PanelButton {
        objectName: "facePower"
        x: 526; y: 11; width: 70
        label: unit.bypassed ? "BYPASSED" : "IN"
        hint: unit.bypassed ? "Bypassed. Click to process" : "Processing. Click to bypass"
        onClicked: unit.bypassClicked()
    }

    FaceDrumKitRow {
        id: kitRow
        face: unit.face
        x: 12; y: 40
        kitMakerAvailable: unit.kitMakerAvailable
        onKitMakerClicked: unit.kitMakerClicked()
    }

    FaceDrumHitStrip {
        id: strip
        face: unit.face
        x: 12; y: 76; width: 592; height: 132
        onHit: { lamp.lit = true; lampOff.restart() }
    }

    // Detect.
    Caption { x: 20; y: 215; text: "DETECT" }
    Labelled { param: "threshold"; label: "THRESH"; cx: 48; cy: 250 }
    Labelled { param: "reject"; label: "REJECT"; cx: 118; cy: 250 }
    Labelled { param: "retrigger"; label: "RETRIG"; cx: 188; cy: 250 }
    PanelButton {
        objectName: "drumSetFromTrack"
        x: 232; y: 238; width: 108
        label: strip.ghost !== null ? "Use these" : "Set from track"
        usable: strip.levels.length >= 8
        hint: !usable ? "Needs 8 hits; " + strip.levels.length + " heard so far. Play the track."
              : strip.ghost !== null ? "Take the threshold and reference level drawn on the strip"
                                     : "Propose a threshold and reference level from the hits heard"
        onClicked: strip.ghost !== null ? unit.acceptProposal() : strip.ghost = strip.proposal()
    }
    Text {
        objectName: "drumSetReason"
        visible: strip.levels.length < 8
        x: 232; y: 263; text: strip.levels.length + " of 8 hits"
        color: "#aeb4b7"
        font { family: Theme.fontFamily; pixelSize: 9 }
    }

    // Key.
    Rectangle { x: 358; y: 218; width: 1; height: 88; color: "#50000000" }
    Caption { x: 374; y: 215; text: "KEY" }
    FaceDrumSegments { face: unit.face; param: "key_mode"; x: 374; y: 234; labels: ["OFF", "VETO", "TRIGGER"]; segmentWidth: 70 }
    Text {
        objectName: "drumKeyStatus"
        readonly property bool wrong: unit.keyMode !== 0 && !unit.keyed
        x: 374; y: 264; width: 224
        wrapMode: Text.Wrap
        text: wrong ? "Choose a key bus on the insert."
              : unit.keyed && unit.keyMode === 0 ? "Key bus connected, not used."
              : unit.keyed ? "Key bus connected." : "No key bus chosen."
        color: wrong ? Theme.caution : "#aeb4b7"
        font { family: Theme.fontFamily; pixelSize: 10 }
    }

    // Sample.
    Rectangle { x: 12; y: 320; width: 592; height: 1; color: "#50000000" }
    Item {
        opacity: unit.sampleDim
        Caption { x: 20; y: 326; text: "SAMPLE" }
        Labelled { param: "level"; label: "LEVEL"; cx: 42; cy: 360 }
        Labelled { param: "dynamics"; label: "DYN"; cx: 102; cy: 360 }
        Labelled { param: "ref_level"; label: "REF"; cx: 162; cy: 360 }
        Labelled { param: "tune"; label: "TUNE"; cx: 222; cy: 360 }
        Labelled { param: "length"; label: "LENGTH"; cx: 282; cy: 360 }
    }
    // Timing.
    Rectangle { x: 322; y: 330; width: 1; height: 90; color: "#50000000" }
    Caption { x: 338; y: 326; text: "TIMING" }
    Labelled { param: "offset"; label: "OFFSET"; cx: 362; cy: 360 }
    FaceDrumSegments { face: unit.face; param: "polarity"; x: 404; y: 344; labels: ["+", "\u2212"]; segmentWidth: 30 }
    PanelButton {
        objectName: "drumAlign"
        x: 478; y: 344; width: 120
        label: "Align"
        usable: unit.canAlign
        hint: usable ? "Take the measured offset and polarity between your hit and the sample"
                     : "Needs 8 triggered hits; " + strip.triggered + " so far. Play the track."
        onClicked: unit.align()
    }
    FaceDrumSegments { face: unit.face; param: "timing"; x: 404; y: 374; labels: ["LIVE", "ALIGNED"]; segmentWidth: 68 }
    Text {
        objectName: "drumLatency"
        x: 404; y: 402; width: 196
        wrapMode: Text.Wrap
        text: unit.face.now("timing").step === 1 ? "10 ms of delay, reported to the track."
                                                 : "No delay: the sample starts just after the hit."
        color: "#aeb4b7"
        font { family: Theme.fontFamily; pixelSize: 9 }
    }

    // Listen and mix.
    Rectangle { x: 12; y: 430; width: 592; height: 1; color: "#50000000" }
    Caption { x: 20; y: 444; text: "LISTEN" }
    FaceDrumSegments { face: unit.face; param: "listen"; x: 70; y: 437; labels: ["OFF", "SAMPLE", "REJECTED", "KEY"]; segmentWidth: 64 }
    FaceDrumMix { face: unit.face; x: 344; y: 433; width: 256 }
}
