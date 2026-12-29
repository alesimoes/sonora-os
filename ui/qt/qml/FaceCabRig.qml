// SPDX-License-Identifier: GPL-3.0-or-later
//
// The cabinet a head plays through, inside AS Amp's editor (ADR-0417 sections 7
// and 9), 900 x 330 between the head's front and the shelf: AS Cab's own parts
// (FaceCabFront, FaceCabPlate, FaceCabCurve) over AS Amp's parameters.
//
// Choice 0 of shape, speaker and microphone is "matched": resolved here as
// common/cabinets/rig.h does, and printed as "matched: <name>". With "cab" off
// the microphone and the curve are not drawn, but shape and speaker stay, since
// they still load the power stage, and a line says so. HEAD is here too: off, the
// input goes straight into this cabinet (ADR-0417 section 10).
import QtQuick
import Sonora

Item {
    id: rig
    required property FaceBridge face
    // panelFaceSpec: cabinets (cabinet_catalog_map.h).
    required property var spec
    readonly property var keys: ["cab", "cab_shape", "cab_speaker", "cab_mic", "cab_position", "cab_distance", "head_on", "cab_mic_on"]

    property bool bypassed: false
    // Where the choice lists open: they fit inside this item.
    property Item popupParent: rig
    readonly property var ids: ({ position: "cab_position", distance: "cab_distance" })

    // What is heard, as cabinets::rig() resolves it: 0 is "matched", which
    // follows the head; a shape chosen by hand brings its own usual speaker.
    readonly property var plays: {
        const cabs = spec.cabinets
        if (cabs === undefined || !face.has("cab")) return null
        const voice = face.now("voice").step
        const partner = cabs.partners.find(q => q.voice === voice) || cabs.partners[0]
        const shapes = cabs.list.filter(c => c.shape)
        const shape = face.now("cab_shape").step
        const speakerChoice = face.now("cab_speaker").step
        const micChoice = face.now("cab_mic").step
        const own = shape >= 1 && shape <= shapes.length
        const cabinet = own ? shapes[shape - 1] : cabs.list[partner.cabinet - 1]
        const n = speakerChoice >= 1 && speakerChoice <= cabs.speakers.length ? speakerChoice
                  : own ? cabinet.matched : partner.speaker
        const mic = micChoice >= 1 && micChoice <= cabs.mics.length ? micChoice - 1 : partner.mic
        return { on: face.now("cab").step === 1, chosen: shape > 0 || speakerChoice > 0 || micChoice > 0,
                 sourced: partner.sourced, cabinet: cabinet, speaker: cabs.speakers[n - 1],
                 mic: mic, micName: cabs.mics[mic].name }
    }
    readonly property bool on: plays !== null && plays.on
    readonly property bool headOff: face.now("head_on").step === 0
    readonly property bool micOff: face.has("cab_mic_on") && face.now("cab_mic_on").step === 0
    // "cab_position" choices, centre outwards.
    readonly property var spotOrder: {
        const spots = spec.cabinets !== undefined ? spec.cabinets.spots : []
        const order = spots.map((s, i) => i)
        order.sort((a, b) => spots[a].radius - spots[b].radius)
        return order
    }
    // The letter of an AS Cab later on this track that still plays; "": none.
    readonly property string secondCabinet: {
        const inserts = face.inserts
        if (inserts === null || inserts.panelTrack < 0) return ""
        const strip = inserts.strips[inserts.panelTrack]
        if (strip === undefined) return ""
        const found = strip.slots.find((s, i) => i > inserts.panelSlot && s.present && s.name === "AS Cab"
                                                 && s.active !== false && s.bypass !== true)
        return found !== undefined ? found.letter : ""
    }

    objectName: "faceCabRig"
    width: 900
    height: plays !== null ? 330 : 0
    visible: plays !== null

    component Label: Text {
        color: "#a9a69e"
        font { family: Theme.fontFamily; pixelSize: 10; weight: Font.Bold }
    }

    component Choice: ChoiceDropDown {
        id: pickList
        required property Item host
        required property string param
        required property string playing
        objectName: "faceCabRigChoice_" + param
        x: 390; width: 196; height: 26
        key: param
        labels: pickList.host.face.spec(param).choices
        current: pickList.host.face.now(param).step
        shownText: current === 0 ? "matched: " + playing : ""
        popupParent: pickList.host.popupParent
        wheelSteps: pickList.host.face.wheelEnabled
        onPicked: (i) => pickList.host.face.pick(pickList.param, i)
        onReset: pickList.host.face.reset(pickList.param)
    }

    Rectangle { x: 18; y: 2; width: 864; height: 326; radius: 8; color: "#16171a" }

    FaceCabFront {
        x: 24
        scale: 0.59
        transformOrigin: Item.TopLeft
        wordScale: 1.6
        face: rig.face
        spec: rig.spec
        cabinet: rig.plays !== null ? rig.plays.cabinet : null
        spotOrder: rig.spotOrder
        ids: rig.ids
        mic: rig.plays !== null ? rig.plays.mic : 0
        miked: rig.on
    }

    FaceCabPlate {
        x: 296; y: 10
        speaker: rig.plays !== null ? rig.plays.speaker : null
        count: rig.plays !== null ? rig.plays.cabinet.speakers.length : 0
    }
    FaceCabPush {
        objectName: "faceCabRigOn"
        x: 746; y: 10; width: 122
        label: rig.on ? "Cabinet on" : "Cabinet off"
        held: rig.on
        onPicked: (modifiers) => {
            if (modifiers & Qt.AltModifier) rig.face.reset("cab")
            else rig.face.pick("cab", rig.on ? 0 : 1)
        }
    }

    FaceCabPush {
        objectName: "faceCabRigHead"
        visible: rig.face.has("head_on")
        x: 746; y: 46; width: 122
        label: rig.headOff ? "Head off" : "Head on"
        held: !rig.headOff
        onPicked: (modifiers) => {
            if (modifiers & Qt.AltModifier) rig.face.reset("head_on")
            else rig.face.pick("head_on", rig.headOff ? 1 : 0)
        }
    }

    Label { x: 296; y: 93; text: "SHAPE" }
    Choice { host: rig; y: 86; param: "cab_shape"; playing: rig.plays !== null ? rig.plays.cabinet.name : "" }
    Label { x: 296; y: 125; text: "SPEAKER" }
    Choice { host: rig; y: 118; param: "cab_speaker"; playing: rig.plays !== null ? rig.plays.speaker.name : "" }

    Item {
        objectName: "faceCabRigMiked"
        visible: rig.on
        Label { x: 296; y: 157; text: "MICROPHONE" }
        Choice { host: rig; y: 150; width: 132; param: "cab_mic"; playing: rig.plays !== null ? rig.plays.micName : "" }
        // Off: speakers and box, no microphone's colour; position and distance
        // still say where it is heard from. Without the cabinet there is neither.
        FaceCabPush {
            objectName: "faceCabRigMic"
            visible: rig.face.has("cab_mic_on")
            x: 528; y: 149; width: 58
            label: rig.micOff ? "Mic off" : "Mic on"
            held: !rig.micOff
            onPicked: (modifiers) => {
                if (modifiers & Qt.AltModifier) rig.face.reset("cab_mic_on")
                else rig.face.pick("cab_mic_on", rig.micOff ? 1 : 0)
            }
        }
        Label { x: 296; y: 184; text: "POSITION, CENTRE TO EDGE" }
        Repeater {
            model: rig.spotOrder
            FaceCabPush {
                required property int index
                required property var modelData
                objectName: "faceCabRigSpot_" + modelData
                x: 296 + index * 58.5; y: 198; width: 56; height: 26
                label: rig.spec.cabinets.spots[modelData].name
                held: rig.face.now("cab_position").step === modelData
                onPicked: (modifiers) => {
                    if (modifiers & Qt.AltModifier) rig.face.reset("cab_position")
                    else rig.face.pick("cab_position", modelData)
                }
            }
        }
        FaceCabBar {
            face: rig.face
            maxDistance: rig.spec.cabinets !== undefined ? rig.spec.cabinets.maxDistance : 1
            x: 296; y: 232; width: 290
            param: "cab_distance"
            caption: "DISTANCE"
            live: false
            keyStep: 1 / maxDistance
        }
        FaceCabCurve { x: 632; y: 94; width: 232; height: 150; face: rig.face }
    }

    Text {
        objectName: "faceCabRigOff"
        x: 296; y: 282; width: 572
        visible: rig.plays !== null && !rig.on
        wrapMode: Text.WordWrap
        text: rig.headOff ? "Head and cabinet off: nothing is simulated."
                          : "Cabinet off: no microphone is simulated. Shape and speaker still load the power stage."
        color: "#d7d9de"
        font { family: Theme.fontFamily; pixelSize: 11 }
    }
    Rectangle {
        objectName: "faceCabRigTwo"
        x: 296; y: 282; width: 572; height: 38; radius: 4
        visible: rig.on && !rig.bypassed && rig.secondCabinet !== ""
        color: "#5a3a12"
        border.color: "#e8a13a"
        Text {
            anchors { fill: parent; margins: 6 }
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.WordWrap
            text: "TWO CABINETS: AS Cab in insert " + rig.secondCabinet + " follows this one. "
                  + "Turn this cabinet off, or bypass AS Cab."
            color: "#f4e6cc"
            font { family: Theme.fontFamily; pixelSize: 11; weight: Font.DemiBold }
        }
    }
}
