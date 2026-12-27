// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Mastering: the faceplate of the fourteen-stage console
// (plugins/native/mastering2, ADR-0389). From top to bottom: the Master button
// with what it is doing and the destination; the stages in order as tiles; the
// chosen stage's panel; and the deck that is always in view.
//
// Every parameter has a control here (FaceMastering2.js), so the generic list
// under a faceplate stays empty. A stage the operator touches becomes manual:
// the next Master leaves it as it is.
//
// `master` is the Master button's controller (master_console_controller.h), or
// null in a build without the analyser: the console then works by hand.
import QtQuick
import Sonora
import "FaceMastering2.js" as M

FacePanel {
    id: plate
    required property FaceBridge face
    property bool bypassed: false
    signal bypassClicked()
    readonly property var covered: M.covered()
    property var master: typeof masterConsole !== "undefined" ? masterConsole : null
    // Opens on the low end: the stage that is looked at most.
    property int chosen: 4
    readonly property bool busy: master !== null && master.busy
    readonly property var reasons: master !== null ? master.reasons : []
    function reasonOf(stage) { return stage < reasons.length ? reasons[stage] : "" }

    objectName: "faceplate_mastering2"
    height: 460
    paintTop: "#2c343b"
    paintBottom: "#232a30"
    ink: "#efe6c8"
    finish: "brushed"

    function tellMaster() {
        if (master !== null && face.inserts !== null) master.show(face.inserts.panelTrack, face.inserts.panelSlot)
    }
    Component.onCompleted: tellMaster()
    Connections {
        target: plate.face.inserts
        function onPanelChanged() { plate.tellMaster() }
    }
    Connections {
        target: plate.face
        function onEdited(key) {
            const stage = M.stageOf(key)
            if (stage < 0 || key === M.manualKey(stage)) return
            // Straight to the model: this is not a second edit by hand.
            if (plate.face.now(M.manualKey(stage)).step !== 1) plate.face.inserts.paramStep(M.manualKey(stage), 1)
        }
    }

    Text {
        x: 34; y: 12
        text: "AS Mastering"
        color: plate.ink
        font { family: Theme.fontFamily; pixelSize: 18; weight: Font.Bold }
    }
    FaceMastering2Button {
        objectName: "m2Bypass"
        face: plate.face
        x: 166; y: 13; width: 72; height: 24
        lit: !plate.bypassed
        textOn: "IN"; textOff: "BYPASSED"; lamp: "#5fb3a1"
        hint: plate.bypassed ? "Out of circuit. Click to put it in" : "In circuit. Click to bypass"
        onClicked: plate.bypassClicked()
    }
    FaceMastering2Button {
        objectName: "m2Master"
        face: plate.face
        x: 250; y: 8; width: 104; height: 34; textPx: 14
        visible: plate.master !== null
        enabled: plate.master !== null && (plate.busy || plate.master.unavailable === "")
        lit: !plate.busy
        textOn: "MASTER"; textOff: "CANCEL"
        hint: plate.busy ? "Stop; nothing is changed"
                         : "Measure the mix as it enters the console and set the stages, each with its reason. Stages marked M are left alone"
        onClicked: if (plate.busy) plate.master.cancel(); else plate.master.master()
    }
    FaceMastering2Button {
        objectName: "m2Undo"
        face: plate.face
        x: 362; y: 13; width: 52; height: 24
        visible: plate.master !== null
        enabled: plate.master !== null && plate.master.canUndo
        textOn: "UNDO"
        hint: "Put every setting back as it was before the last Master"
        onClicked: plate.master.undo()
    }
    // What the button is doing, or why it did not work: it stays until the next press.
    Text {
        objectName: "m2Status"
        x: 424; y: 6; width: 232; height: 42
        verticalAlignment: Text.AlignVCenter
        wrapMode: Text.WordWrap; elide: Text.ElideRight; maximumLineCount: 3
        text: plate.master === null ? "Set the stages by hand: this build has no analyser."
            : plate.master.status !== "" ? plate.master.status : plate.master.unavailable
        color: plate.master !== null && plate.master.failed ? "#ff9d84" : plate.ink
        font { family: Theme.fontFamily; pixelSize: 11 }
    }
    Text {
        x: 666; y: 8
        text: "DESTINATION"; color: plate.ink; opacity: 0.75
        font { family: Theme.fontFamily; pixelSize: 9; weight: Font.Bold }
    }
    FaceMastering2Choice { face: plate.face; param: "destination"; x: 666; y: 22; width: 200; height: 22 }

    Row {
        x: 34; y: 54
        spacing: 1.5
        Repeater {
            model: M.stages.length
            FaceMastering2Tile {
                required property int index
                face: plate.face
                stage: index
                chosen: plate.chosen === index
                reason: plate.reasonOf(index)
                ink: plate.ink
                onPicked: plate.chosen = index
            }
        }
    }
    FaceMastering2Stage {
        x: 34; y: 150
        face: plate.face
        stage: plate.chosen
        reason: plate.reasonOf(plate.chosen)
        summary: plate.master !== null ? plate.master.summary : ""
        fixes: plate.master !== null ? plate.master.fixInMix : []
        ink: plate.ink
    }
    FaceMastering2Deck {
        x: 34; y: 342
        face: plate.face
        ink: plate.ink
        summary: plate.master !== null ? plate.master.summary : ""
        fixes: plate.master !== null ? plate.master.fixInMix : []
    }
}
