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

    component Push: Rectangle {
        id: push
        property string label
        property bool held: false
        signal picked(int modifiers)
        height: 28
        radius: 4
        color: held ? "#2f6fa8" : "#202226"
        border.color: activeFocus ? "#eef0f4" : "#4a4d55"
        activeFocusOnTab: true
        Accessible.role: Accessible.RadioButton
        Accessible.name: label
        Accessible.checked: held
        Accessible.onPressAction: picked(0)
        Keys.onSpacePressed: picked(0)
        Keys.onReturnPressed: picked(0)
        Text {
            anchors.centerIn: parent
            text: push.label
            color: "#eef0f4"
            font { family: Theme.fontFamily; pixelSize: 11 }
        }
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: (m) => push.picked(m.modifiers)
        }
    }

    // A horizontal slider of one parameter. `live` false: the parameter restarts
    // the response, so it is set once, when the handle is let go.
    component Bar: Item {
        id: bar
        property FaceBridge face
        property real maxDistance: 1
        property string param
        property string caption
        property bool live: true
        property real keyStep: 0.01
        // Where a handle not yet let go stands; -1: at the parameter.
        property real pending: -1
        readonly property real position: pending >= 0 ? pending : bar.face.now(param).position
        readonly property string shown: pending >= 0 ? (pending * maxDistance).toFixed(1) + " cm"
                                                     : bar.face.shownText(param)
        function set(p) {
            const to = Math.max(0, Math.min(1, p))
            if (to === bar.face.now(param).position) return
            bar.face.begin()
            bar.face.move(param, to)
            bar.face.end()
        }
        objectName: "faceCabBar_" + param
        height: 40
        z: typer.visible ? 50 : 0
        visible: bar.face.has(param)
        activeFocusOnTab: true
        Accessible.role: Accessible.Slider
        Accessible.name: bar.face.spec(param).name
        Accessible.description: shown
        Keys.onLeftPressed: set(position - keyStep)
        Keys.onDownPressed: set(position - keyStep)
        Keys.onRightPressed: set(position + keyStep)
        Keys.onUpPressed: set(position + keyStep)
        Label { text: bar.caption }
        Label { anchors.right: parent.right; text: bar.shown; color: "#eef0f4" }
        Rectangle { y: 26; width: parent.width; height: 4; radius: 2; color: "#44474f" }
        Rectangle {
            x: bar.position * bar.width - width / 2
            y: 20
            width: 16; height: 16; radius: 8
            color: "#d7d9de"
            border.color: bar.activeFocus ? "#e8a13a" : "#1c1d21"
        }
        MouseArea {
            objectName: "faceCabBarArea_" + bar.param
            y: 16
            x: -8
            width: parent.width + 16
            height: 24
            preventStealing: true
            function at(m) { return Math.max(0, Math.min(1, (m.x - 8) / bar.width)) }
            onPressed: (m) => {
                bar.forceActiveFocus()
                if (m.modifiers & Qt.AltModifier) { bar.face.reset(bar.param); return }
                if (bar.live) { bar.face.begin(); bar.face.move(bar.param, at(m)) }
                else bar.pending = at(m)
            }
            onPositionChanged: (m) => {
                if (bar.pending >= 0) bar.pending = at(m)
                else if (bar.live && bar.face.moving === bar.param) bar.face.move(bar.param, at(m))
            }
            onReleased: {
                if (bar.pending >= 0) {
                    const to = bar.pending
                    bar.pending = -1
                    bar.set(to)
                } else if (bar.face.moving === bar.param) {
                    bar.face.end()
                }
            }
            onCanceled: {
                bar.pending = -1
                if (bar.face.moving === bar.param) bar.face.end()
            }
            onDoubleClicked: typer.begin()
        }
        FaceTyper {
            id: typer
            face: bar.face
            param: bar.param
            anchors.horizontalCenter: parent.horizontalCenter
            y: 12
        }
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
        labels: cab.face.spec("cabinet").labels
        current: cab.face.now("cabinet").step
        popupParent: cab
        wheelSteps: cab.face.wheelEnabled
        onPicked: (i) => cab.face.pick("cabinet", i)
        onReset: cab.face.reset("cabinet")
    }
    Push {
        objectName: "faceCabGrille"
        x: 264; y: 13; width: 84
        label: cab.grille ? "Grille on" : "Grille off"
        held: cab.grille
        onPicked: cab.grille = !cab.grille
    }
    Push {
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
        labels: cab.face.spec("speaker").labels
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
        Push {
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
        Push {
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

    Bar {
        face: cab.face
        maxDistance: cab.spec.cabinets.maxDistance
        x: 196; y: 480; width: 226
        visible: cab.shaped
        param: "distance"
        caption: "DISTANCE"
        live: false
        keyStep: 1 / cab.spec.cabinets.maxDistance
    }
    Bar { face: cab.face; x: 446; y: 470; width: 204; param: "low_cut"; caption: "LOW CUT" }
    Bar { face: cab.face; x: 674; y: 470; width: 204; param: "high_cut"; caption: "HIGH CUT" }
    Bar { face: cab.face; x: 446; y: 516; width: 204; param: "output"; caption: "OUTPUT" }
    Bar { face: cab.face; x: 674; y: 516; width: 204; param: "mix"; caption: "MIX" }
}
