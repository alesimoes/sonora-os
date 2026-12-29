// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Amp while VOICE stands at a head (ADR-0417 section 7): the head's own
// front, a file each, over a shelf that is the same for all of them: the voice
// list, input, gate, tight, sag, mix and output. A head is changed from the
// list; its knobs keep their values. With HEAD off, whatever the voice, the front
// gives way to a strip (FaceHeadOff.qml) and the cabinet is what is left.
import QtQuick
import Sonora

Item {
    id: amp
    required property FaceBridge face
    // panelFaceSpec: variantFrom, covered, cabinets (cabinet_catalog_map.h).
    required property var spec
    property bool bypassed: false
    signal bypassClicked()
    readonly property var covered: spec.covered
    readonly property bool headOff: face.now("head_on").step === 0
    readonly property int index: face.now("voice").step - spec.variantFrom
    // In the order of the choice.
    readonly property var fronts: ["FaceHeadRazor.qml", "FaceHeadBrass.qml", "FaceHeadCrownHead.qml",
        "FaceHeadAnvil.qml", "FaceHeadChime.qml", "FaceHeadBulwark.qml", "FaceHeadForge.qml", "FaceHeadEmber.qml",
        "FaceHeadApex.qml"]

    objectName: "faceplate_heads"
    width: 900
    height: front.height + cabinet.height + shelf.height

    Loader {
        id: front
        readonly property string file: amp.headOff ? "FaceHeadOff.qml" : amp.index >= 0 && amp.index < amp.fronts.length ? amp.fronts[amp.index] : ""
        onFileChanged: load()
        Component.onCompleted: load()
        function load() {
            if (file === "") source = ""
            else setSource(file, { face: amp.face })
        }
        Binding { target: front.item; property: "bypassed"; value: amp.bypassed; when: front.item !== null }
        Connections {
            target: front.item
            function onBypassClicked() { amp.bypassClicked() }
        }
    }
    FaceCabRig {
        id: cabinet
        y: front.height
        face: amp.face
        spec: amp.spec
        bypassed: amp.bypassed
    }
    FaceHeadShelf {
        id: shelf
        y: front.height + cabinet.height
        plays: cabinet.plays
        face: amp.face
        spec: amp.spec
    }
}
