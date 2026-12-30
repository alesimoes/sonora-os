// SPDX-License-Identifier: GPL-3.0-or-later
//
// What AS Amp's cabinet keeps under ADVANCED, 900 x 100: the speaker, the two
// cuts and the own file's trim and normalise. Only what does something now is
// shown.
import QtQuick
import Sonora

Item {
    id: more
    // FaceCabRig.
    required property Item host
    readonly property FaceBridge face: host.face
    // The speaker also loads the power stage, so it stays while a head plays.
    readonly property bool hasSpeaker: host.shaped ? host.on || !host.headOff : !host.headOff
    readonly property bool hasCuts: host.on
    readonly property bool hasFile: host.on && host.own
    function moved(key) {
        return face.has(key) && Math.abs(face.now(key).position - face.spec(key).defaultPosition) > 0.001
    }
    readonly property bool changed: (hasSpeaker && moved("cab_speaker"))
        || (hasCuts && (moved("cab_low_cut") || moved("cab_high_cut")))
        || (hasFile && (moved("cab_trim") || moved("cab_normalise")))

    objectName: "faceCabAdvanced"
    width: 900
    height: 100

    component Label: Text {
        color: "#a9a69e"
        font { family: Theme.fontFamily; pixelSize: 10; weight: Font.Bold }
    }
    component Switch: FaceCabPush {
        id: flip
        required property string param
        required property string words
        readonly property bool lit: more.face.now(param).step === 1
        objectName: "faceCabAdvanced_" + param
        visible: more.hasFile && more.face.has(param)
        label: words + (lit ? " on" : " off")
        held: lit
        onPicked: (modifiers) => {
            if (modifiers & Qt.AltModifier) more.face.reset(flip.param)
            else more.face.pick(flip.param, flip.lit ? 0 : 1)
        }
    }

    Rectangle { x: 30; width: 840; height: 1; color: "#3c3f45" }
    Item {
        visible: more.hasSpeaker
        Label { x: 30; y: 17; text: more.host.shaped ? "SPEAKER" : "SPEAKER (POWER STAGE)" }
        FaceCabChoice {
            host: more.host; x: 30; y: 36; width: 240
            param: "cab_speaker"
            shownText: current === 0 && more.host.plays !== null ? "matched: " + more.host.plays.load.name : ""
        }
    }
    Item {
        visible: more.hasCuts
        FaceCabBar { face: more.face; x: 296; y: 17; width: 135; param: "cab_low_cut"; caption: "LOW CUT" }
        FaceCabBar { face: more.face; x: 451; y: 17; width: 135; param: "cab_high_cut"; caption: "HIGH CUT" }
    }
    Switch { x: 632; y: 24; width: 108; param: "cab_trim"; words: "Trim" }
    Switch { x: 746; y: 24; width: 122; param: "cab_normalise"; words: "Normalise" }
}
