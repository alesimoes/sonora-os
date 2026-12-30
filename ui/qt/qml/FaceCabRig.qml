// SPDX-License-Identifier: GPL-3.0-or-later
//
// The cabinet a head plays through, inside AS Amp's editor (ADR-0417 sections 7
// and 9), 900 x 330 (430 with ADVANCED) between the head's front and the shelf: AS Cab's own parts
// (FaceCabFront, FaceCabPlate, FaceCabCurve) over AS Amp's parameters.
//
// CABINET is one list over two parameters: "cab_shape" and "cab_box" (the older
// cabinets and the operator's own response file). Day to day controls are here;
// speaker, cuts, trim and normalise are FaceCabAdvanced's.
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
    // "cab_box" at own plays a file (no speaker, no microphone); past it, an
    // older cabinet, miked but with no speaker choice and no distance.
    readonly property var plays: {
        const cabs = spec.cabinets
        if (cabs === undefined || !face.has("cab")) return null
        const voice = face.now("voice").step
        const partner = cabs.partners.find(q => q.voice === voice) || cabs.partners[0]
        const shapes = cabs.list.filter(c => c.shape)
        const shape = face.now("cab_shape").step
        const speakerChoice = face.now("cab_speaker").step
        const micChoice = face.now("cab_mic").step
        const box = Math.max(0, face.now("cab_box").step)
        const byHand = shape >= 1 && shape <= shapes.length
        const shaped = byHand ? shapes[shape - 1] : cabs.list[partner.cabinet - 1]
        const n = speakerChoice >= 1 && speakerChoice <= cabs.speakers.length ? speakerChoice
                  : byHand ? shaped.matched : partner.speaker
        const own = box === 1
        const older = box >= 2
        const cabinet = own ? { name: "Own response" } : older ? cabs.list[box - 2] : shaped
        const mic = micChoice >= 1 && micChoice <= cabs.mics.length ? micChoice - 1 : older ? 0 : partner.mic
        return { on: face.now("cab").step === 1,
                 chosen: box > 0 || shape > 0 || speakerChoice > 0 || micChoice > 0,
                 sourced: partner.sourced, box: box, own: own, older: older, cabinet: cabinet,
                 matchedName: cabs.list[partner.cabinet - 1].name,
                 speaker: box === 0 ? cabs.speakers[n - 1] : null, load: cabs.speakers[n - 1],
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
    readonly property bool own: plays !== null && plays.own
    readonly property bool older: plays !== null && plays.older
    readonly property bool shaped: plays !== null && plays.box === 0
    // Another insert of this strip that plays a cabinet too: {letter, name}.
    readonly property var secondCabinet: {
        const inserts = face.inserts
        if (inserts === null || inserts.panelTrack < 0) return null
        const strip = inserts.strips[inserts.panelTrack]
        if (strip === undefined) return null
        const found = inserts.otherCabinet(rig.headOff)
        if (found.slot === undefined || strip.slots[found.slot] === undefined) return null
        return { letter: strip.slots[found.slot].letter, name: found.name }
    }

    property bool advanced: false
    readonly property string panelSlotKey: face.inserts !== null
        ? face.inserts.panelTrack + ":" + face.inserts.panelSlot : ""
    onPanelSlotKeyChanged: advanced = false
    // Nothing under ADVANCED does anything with head and cabinet both off.
    readonly property bool hasAdvanced: plays !== null && (on || !headOff)

    // The CABINET list: matched, the shapes, the older ones, the own file.
    readonly property var shapeNames: face.has("cab_shape") ? face.spec("cab_shape").choices.slice(1) : []
    readonly property var olderNames: face.has("cab_box") ? face.spec("cab_box").choices.slice(2) : []
    readonly property var cabinetNames: ["matched: " + (plays !== null ? plays.matchedName : "")]
        .concat(shapeNames, olderNames, ["own response (file)"])
    readonly property int cabinetIndex: {
        if (plays === null) return -1
        if (plays.own) return cabinetNames.length - 1
        return plays.older ? shapeNames.length + plays.box - 1 : Math.max(0, face.now("cab_shape").step)
    }
    function pickCabinet(i) {
        const shape = i <= shapeNames.length
        const box = shape ? 0 : i === cabinetNames.length - 1 ? 1 : i - shapeNames.length + 1
        const picks = []
        if (shape && face.now("cab_shape").step !== i) picks.push(["cab_shape", i])
        if (face.now("cab_box").step !== box) picks.push(["cab_box", box])
        if (picks.length === 1) face.pick(picks[0][0], picks[0][1])
        if (picks.length < 2) return
        // Both in one gesture, so one undo.
        face.begin()
        for (const [key, step] of picks) face.move(key, step / Math.max(1, face.spec(key).labels.length - 1))
        face.end()
    }

    objectName: "faceCabRig"
    width: 900
    height: plays === null ? 0 : advanced && hasAdvanced ? 430 : 330
    visible: plays !== null

    component Label: Text {
        color: "#a9a69e"
        font { family: Theme.fontFamily; pixelSize: 10; weight: Font.Bold }
    }

    Rectangle { x: 18; y: 2; width: 864; height: rig.height - 4; radius: 8; color: "#16171a" }

    FaceCabFront {
        x: 24
        scale: 0.59
        transformOrigin: Item.TopLeft
        wordScale: 1.6
        face: rig.face
        spec: rig.spec
        cabinet: rig.plays !== null && !rig.own ? rig.plays.cabinet : null
        spotOrder: rig.spotOrder
        ids: rig.ids
        mic: rig.plays !== null ? rig.plays.mic : 0
        miked: rig.on && !rig.own
    }

    Label {
        objectName: "faceCabRigOwn"
        visible: rig.own
        x: 24; y: 100; width: 264
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        text: "YOUR OWN RESPONSE\n\nChoose the file in the list below the panel."
    }
    // An older cabinet or the own file: no speaker to print, its name instead.
    Rectangle {
        objectName: "faceCabRigName"
        visible: rig.plays !== null && !rig.shaped
        x: 296; y: 10; width: 434; height: 68; radius: 4
        color: "#c9ccd1"
        Text {
            anchors { fill: parent; margins: 16 }
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            text: rig.plays !== null ? rig.plays.cabinet.name : ""
            color: "#141518"
            font { family: Theme.fontFamily; pixelSize: 20; weight: Font.Bold }
        }
    }

    FaceCabPlate {
        x: 296; y: 10
        speaker: rig.plays !== null ? rig.plays.speaker : null
        count: rig.plays !== null && rig.shaped ? rig.plays.cabinet.speakers.length : 0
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

    Label { x: 296; y: 93; text: "CABINET" }
    FaceCabChoice {
        host: rig; x: 390; y: 86
        param: "cab_shape"
        labels: rig.cabinetNames
        current: rig.cabinetIndex
        onChosen: (i) => rig.pickCabinet(i)
        onBack: { rig.face.reset("cab_box"); rig.face.reset("cab_shape") }
    }

    Item {
        objectName: "faceCabRigMiked"
        visible: rig.on
        Item {
            visible: !rig.own
            Label { x: 296; y: 125; text: "MICROPHONE" }
            FaceCabChoice {
                host: rig; x: 390; y: 118; width: rig.shaped ? 132 : 196
                param: "cab_mic"
                shownText: current === 0 && rig.plays !== null ? "matched: " + rig.plays.micName : ""
            }
            // Off: speakers and box, no microphone's colour; position and distance
            // still say where it is heard from. The older cabinets have no such switch.
            FaceCabPush {
                objectName: "faceCabRigMic"
                visible: rig.face.has("cab_mic_on") && rig.shaped
                x: 528; y: 117; width: 58
                label: rig.micOff ? "Mic off" : "Mic on"
                held: !rig.micOff
                onPicked: (modifiers) => {
                    if (modifiers & Qt.AltModifier) rig.face.reset("cab_mic_on")
                    else rig.face.pick("cab_mic_on", rig.micOff ? 1 : 0)
                }
            }
            Label { x: 296; y: 152; text: "POSITION, CENTRE TO EDGE" }
            Repeater {
                model: rig.spotOrder
                FaceCabPush {
                    required property int index
                    required property var modelData
                    objectName: "faceCabRigSpot_" + modelData
                    x: 296 + index * 58.5; y: 166; width: 56; height: 26
                    label: rig.spec.cabinets.spots[modelData].name
                    held: rig.face.now("cab_position").step === modelData
                    onPicked: (modifiers) => {
                        if (modifiers & Qt.AltModifier) rig.face.reset("cab_position")
                        else rig.face.pick("cab_position", modelData)
                    }
                }
            }
        }
        Item {
            visible: rig.shaped
            FaceCabBar {
                face: rig.face
                maxDistance: rig.spec.cabinets !== undefined ? rig.spec.cabinets.maxDistance : 1
                x: 296; y: 204; width: 290
                param: "cab_distance"
                caption: "DISTANCE"
                live: false
                keyStep: 1 / maxDistance
            }
        }
        FaceCabCurve { x: 632; y: 94; width: 232; height: 130; face: rig.face }
    }

    FaceCabPush {
        objectName: "faceCabRigAdvanced"
        visible: rig.hasAdvanced
        x: 746; y: 250; width: 122; height: 26
        // Says so while a setting hidden under it is not at its default.
        label: (rig.advanced ? "Hide advanced" : "Advanced") + (more.changed && !rig.advanced ? " (set)" : "")
        held: rig.advanced
        onPicked: rig.advanced = !rig.advanced
    }
    FaceCabAdvanced {
        id: more
        y: 326
        visible: rig.advanced && rig.hasAdvanced
        host: rig
    }

    Text {
        objectName: "faceCabRigOff"
        x: 296; y: 282; width: 572
        visible: rig.plays !== null && !rig.on
        wrapMode: Text.WordWrap
        text: rig.headOff ? "Head and cabinet off: nothing is simulated."
                          : "Cabinet off: no microphone is simulated. The cabinet shape and speaker still load the power stage."
        color: "#d7d9de"
        font { family: Theme.fontFamily; pixelSize: 11 }
    }
    Rectangle {
        objectName: "faceCabRigTwo"
        x: 296; y: 282; width: 572; height: 38; radius: 4
        visible: rig.on && !rig.bypassed && rig.secondCabinet !== null
        color: "#5a3a12"
        border.color: "#e8a13a"
        Text {
            anchors { fill: parent; margins: 6 }
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.WordWrap
            text: rig.secondCabinet === null ? ""
                  : "TWO CABINETS: " + rig.secondCabinet.name + " in insert " + rig.secondCabinet.letter
                    + " plays one too. Turn this cabinet off, or "
                    + (rig.secondCabinet.name === "AS Cab" ? "bypass AS Cab." : "that one.")
            color: "#f4e6cc"
            font { family: Theme.fontFamily; pixelSize: 11; weight: Font.DemiBold }
        }
    }
}
