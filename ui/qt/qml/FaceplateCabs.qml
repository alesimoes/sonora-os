// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Cab while CABINET stands at a cabinet (ADR-0417 section 7), 900 x 560
// (docs/design/classic-heads/cabinets.md): the front with its speakers and the
// microphone (FaceCabFront), what the speaker is (FaceCabPlate), the response
// being heard (FaceCabCurve), and the choices in words beside them. The
// drawing is one way to move the parameters, never the only one.
import QtQuick
import Sonora

Item {
    id: cab
    required property FaceBridge face
    // panelFaceSpec: covered, cabinets (cabinet_catalog_map.h).
    required property var spec
    property bool bypassed: false
    signal bypassClicked()
    readonly property var covered: spec.covered
    readonly property int designWidth: 900
    readonly property int designHeight: 560
    // The chosen cabinet's row; null past the catalogue.
    readonly property var cabinet: {
        const n = face.now("cabinet").step
        return n >= 1 && n <= spec.cabinets.list.length ? spec.cabinets.list[n - 1] : null
    }
    // A shape has a speaker and a distance to choose; an older voicing has not.
    readonly property bool shaped: cabinet !== null && cabinet.shape === true
    // The speaker in it: the choice, or the cabinet's own at MATCHED. Null for
    // a cabinet that has none to name.
    readonly property var speaker: {
        if (!shaped) return null
        const n = face.now("speaker").step
        return spec.cabinets.speakers[(n >= 1 ? n : cabinet.matched) - 1]
    }
    // An older cabinet is offered the first three of each.
    readonly property int micsOffered: shaped ? spec.cabinets.mics.length : 3
    readonly property int spotsOffered: shaped ? spec.cabinets.spots.length : 3
    // "position" choices, centre outwards: their numbers are in the order they were added.
    readonly property var spotOrder: {
        const spots = spec.cabinets.spots
        const order = []
        for (let i = 0; i < spotsOffered; ++i) order.push(i)
        order.sort((a, b) => spots[a].radius - spots[b].radius)
        return order
    }
    property bool grille: false

    objectName: "faceplate_cabs"
    width: designWidth
    height: designHeight

    component Label: Text {
        color: "#a9a69e"
        font { family: Theme.fontFamily; pixelSize: 10; weight: Font.Bold }
    }

    Rectangle { anchors.fill: parent; radius: 8; color: "#16171a" }

    FaceCabFront {
        face: cab.face
        spec: cab.spec
        cabinet: cab.cabinet
        spotOrder: cab.spotOrder
        grille: cab.grille
    }

    Label { x: 24; y: 18; text: "AS Cab"; color: "#eef0f4"; font.pixelSize: 16 }
    ChoiceDropDown {
        x: 96; y: 14; width: 160; height: 26
        key: "cabinet"
        labels: cab.face.spec("cabinet").choices
        current: cab.face.now("cabinet").step
        popupParent: cab
        wheelSteps: cab.face.wheelEnabled
        onPicked: (i) => cab.face.pick("cabinet", i)
        onReset: cab.face.reset("cabinet")
    }
    FaceCabPush {
        objectName: "faceCabGrille"
        x: 264; y: 13; width: 84
        label: cab.grille ? "Grille on" : "Grille off"
        held: cab.grille
        onPicked: cab.grille = !cab.grille
    }
    FaceCabPush {
        objectName: "faceCabBypass"
        x: 354; y: 13; width: 76
        label: cab.bypassed ? "Bypassed" : "In"
        held: !cab.bypassed
        onPicked: cab.bypassClicked()
    }
    Label {
        x: 24; y: 44
        visible: cab.cabinet !== null
        font.weight: Font.Normal
        font.pixelSize: 11
        text: cab.cabinet === null ? ""
              : (cab.cabinet.open ? "open back" : "closed back") + "  /  "
                + (cab.cabinet.slanted ? "angled" : "straight") + "  /  " + cab.cabinet.speakers.length
                + (cab.cabinet.speakers.length === 1 ? " speaker" : " speakers")
    }

    FaceCabPlate {
        x: 446; y: 14
        speaker: cab.speaker
        count: cab.cabinet === null ? 0 : cab.cabinet.speakers.length
    }
    Rectangle {
        x: 446; y: 14; width: 434; height: 68; radius: 4
        visible: cab.speaker === null && cab.cabinet !== null
        color: "#202226"
        Label { x: 16; y: 14; text: "One fixed voicing"; color: "#eef0f4"; font.pixelSize: 14 }
        Label { x: 16; y: 40; text: "No speaker or distance to choose for this cabinet."; font.weight: Font.Normal; font.pixelSize: 11 }
    }

    Label { x: 446; y: 96; visible: cab.shaped; text: "SPEAKER" }
    ChoiceDropDown {
        objectName: "faceCabSpeaker"
        x: 520; y: 90; width: 360; height: 26
        visible: cab.shaped
        key: "speaker"
        labels: cab.face.spec("speaker").choices
        current: cab.face.now("speaker").step
        shownText: current === 0 && cab.speaker !== null ? "matched: " + cab.speaker.name : ""
        popupParent: cab
        wheelSteps: cab.face.wheelEnabled
        onPicked: (i) => cab.face.pick("speaker", i)
        onReset: cab.face.reset("speaker")
    }

    FaceCabCurve { x: 472; y: 124; width: 408; height: 214; face: cab.face }

    Label { x: 446; y: 360; text: "MICROPHONE" }
    Repeater {
        model: cab.micsOffered
        FaceCabPush {
            required property int index
            objectName: "faceCabMicChoice_" + index
            x: 446 + index * 109; y: 376; width: 105
            label: cab.spec.cabinets.mics[index].name
            held: cab.face.now("mic").step === index
            onPicked: (modifiers) => {
                if (modifiers & Qt.AltModifier) cab.face.reset("mic")
                else cab.face.pick("mic", index)
            }
        }
    }
    Label { x: 446; y: 416; text: "POSITION, CENTRE TO EDGE" }
    Repeater {
        model: cab.spotOrder
        FaceCabPush {
            required property int index
            required property var modelData
            objectName: "faceCabSpot_" + modelData
            x: 446 + index * 87.5; y: 432; width: 84
            label: cab.spec.cabinets.spots[modelData].name
            held: cab.face.now("position").step === modelData
            onPicked: (modifiers) => {
                if (modifiers & Qt.AltModifier) cab.face.reset("position")
                else cab.face.pick("position", modelData)
            }
        }
    }

    FaceCabBar {
        face: cab.face
        maxDistance: cab.spec.cabinets.maxDistance
        x: 196; y: 480; width: 226
        visible: cab.shaped
        param: "distance"
        caption: "DISTANCE"
        live: false
        keyStep: 1 / cab.spec.cabinets.maxDistance
    }
    FaceCabBar { face: cab.face; x: 446; y: 470; width: 204; param: "low_cut"; caption: "LOW CUT" }
    FaceCabBar { face: cab.face; x: 674; y: 470; width: 204; param: "high_cut"; caption: "HIGH CUT" }
    FaceCabBar { face: cab.face; x: 446; y: 516; width: 204; param: "output"; caption: "OUTPUT" }
    FaceCabBar { face: cab.face; x: 674; y: 516; width: 204; param: "mix"; caption: "MIX" }
}
