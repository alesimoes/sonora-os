// SPDX-License-Identifier: GPL-3.0-or-later
//
// The selected note: its readout, pitch buttons, dials, added vibrato, split
// and join.
// A fragment of PitchPanel.qml, spliced in at build time by qt/CMakeLists.txt
// where PitchPanel.qml says //#include "PitchInspector.qml"; it uses the ids
// pitchPanel, face and body from there, so it is not a standalone component.

    Rectangle {
        id: inspectorFace
        width: face.width - 2 * Theme.space4 - pitchPanel.canvasWidth - 58 - Theme.space3
        height: pitchPanel.canvasHeight + 2
        radius: Theme.radiusSmall
        color: Theme.raised
        border.color: Theme.borderStrong
        readonly property var ins: pitchPanel.inspector
        readonly property bool none: !ins || ins.none === true
        readonly property bool live: pitchPanel.canEdit && !none
        readonly property bool added: !none && ins.added === true

        Column {
            anchors { fill: parent; margins: Theme.space2 }
            spacing: Theme.space2

            Rectangle {
                width: parent.width
                height: 62
                radius: Theme.radiusSmall
                color: "#0f1418"
                border.color: Theme.borderSubtle
                Text {
                    objectName: "pitchReadout"
                    anchors { left: parent.left; leftMargin: Theme.space3; top: parent.top; topMargin: Theme.space1 }
                    text: inspectorFace.none ? "--" : inspectorFace.ins.name
                    color: "#8fe3c0"
                    font { family: Theme.fontFamily; pixelSize: Theme.textDisplay; weight: Font.DemiBold; features: { "tnum": 1 } }
                }
                Text {
                    anchors { right: parent.right; rightMargin: Theme.space3; top: parent.top; topMargin: Theme.space2 }
                    text: inspectorFace.none ? "" : pitchPanel.signed(inspectorFace.ins.shift, 0) + " ct"
                    color: "#8fe3c0"
                    font { family: Theme.fontFamily; pixelSize: Theme.textTitle; features: { "tnum": 1 } }
                }
                Text {
                    anchors { left: parent.left; leftMargin: Theme.space3; bottom: parent.bottom; bottomMargin: Theme.space1 }
                    text: inspectorFace.none ? "Click a note to edit it" : "sung " + inspectorFace.ins.found
                    color: "#5d8f7a"
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
            }

            Row {
                spacing: Theme.space1
                SButton { objectName: "pitchDown"; text: "-1"; tip: "One semitone down"; implicitWidth: 44; available: inspectorFace.live; onClicked: pitchPanel.nudged(-1) }
                SButton { objectName: "pitchUp"; text: "+1"; tip: "One semitone up"; implicitWidth: 44; available: inspectorFace.live; onClicked: pitchPanel.nudged(1) }
                SButton { objectName: "pitchSplit"; text: "Split"; tip: "Cut the note where you clicked it"; implicitWidth: 60; available: inspectorFace.live; onClicked: pitchPanel.splitClicked() }
                SButton { objectName: "pitchJoin"; text: "Join next"; implicitWidth: 80; available: inspectorFace.live; onClicked: pitchPanel.joinClicked() }
            }

            Grid {
                anchors.horizontalCenter: parent.horizontalCenter
                columns: 3
                columnSpacing: Theme.space4
                rowSpacing: Theme.space1
                PitchDial {
                    objectName: "pitchCentre"
                    label: "CENTRE"
                    live: inspectorFace.live
                    value: inspectorFace.none ? "" : Math.round(inspectorFace.ins.centre) + "%"
                    position: inspectorFace.none ? 0 : inspectorFace.ins.centre / 100
                    onTurned: (p) => pitchPanel.valueMoved("centre", p * 100)
                }
                PitchDial {
                    objectName: "pitchDrift"
                    label: "DRIFT"
                    live: inspectorFace.live
                    value: inspectorFace.none ? "" : Math.round(inspectorFace.ins.drift) + "%"
                    position: inspectorFace.none ? 1 : inspectorFace.ins.drift / 100
                    origin: 1
                    onTurned: (p) => pitchPanel.valueMoved("drift", p * 100)
                }
                PitchDial {
                    objectName: "pitchVibrato"
                    label: "VIBRATO"
                    live: inspectorFace.live
                    value: inspectorFace.none ? "" : Math.round(inspectorFace.ins.vibrato) + "%"
                    position: inspectorFace.none ? 0.5 : inspectorFace.ins.vibrato / 200
                    origin: 0.5
                    onTurned: (p) => pitchPanel.valueMoved("vibrato", p * 200)
                }
                PitchDial {
                    objectName: "pitchTransition"
                    label: "GLIDE"
                    live: inspectorFace.live
                    value: inspectorFace.none ? "" : inspectorFace.ins.transition > 0
                           ? Math.round(inspectorFace.ins.transition) + " ms" : "as sung"
                    position: inspectorFace.none ? 0 : inspectorFace.ins.transition / 1000
                    onTurned: (p) => pitchPanel.valueMoved("transition", p * 1000)
                }
                PitchDial {
                    objectName: "pitchFormant"
                    label: "FORMANT"
                    live: inspectorFace.live
                    value: inspectorFace.none ? "" : pitchPanel.signed(inspectorFace.ins.formant, 0) + " ct"
                    position: inspectorFace.none ? 0.5 : 0.5 + inspectorFace.ins.formant / 1400
                    origin: 0.5
                    onTurned: (p) => pitchPanel.valueMoved("formant", (p - 0.5) * 1400)
                }
                PitchDial {
                    objectName: "pitchGain"
                    label: "GAIN"
                    live: inspectorFace.live
                    value: inspectorFace.none ? "" : pitchPanel.signed(inspectorFace.ins.gain, 1) + " dB"
                    position: inspectorFace.none ? 0.8 : (inspectorFace.ins.gain + 48) / 60
                    origin: 0.8
                    onTurned: (p) => pitchPanel.valueMoved("gain", Math.round(p * 600 - 480) / 10)
                }
            }

            SButton {
                objectName: "pitchAddVibrato"
                width: parent.width
                text: inspectorFace.added ? "Added vibrato: on" : "Add vibrato"
                active: inspectorFace.added
                available: inspectorFace.live
                onClicked: pitchPanel.addVibratoClicked()
            }

            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 2
                PitchDial {
                    objectName: "pitchRate"
                    label: "RATE"
                    live: inspectorFace.live && inspectorFace.added
                    value: inspectorFace.added ? Number(inspectorFace.ins.rate).toFixed(1) + " Hz" : ""
                    position: inspectorFace.added ? inspectorFace.ins.rate / 12 : 5.5 / 12
                    origin: 5.5 / 12
                    onTurned: (p) => pitchPanel.valueMoved("rate", p * 12)
                }
                PitchDial {
                    objectName: "pitchDepth"
                    label: "DEPTH"
                    live: inspectorFace.live && inspectorFace.added
                    value: inspectorFace.added ? Math.round(inspectorFace.ins.depth) + " ct" : ""
                    position: inspectorFace.added ? inspectorFace.ins.depth / 200 : 0.15
                    origin: 0.15
                    onTurned: (p) => pitchPanel.valueMoved("depth", p * 200)
                }
                PitchDial {
                    objectName: "pitchDelay"
                    label: "DELAY"
                    live: inspectorFace.live && inspectorFace.added
                    value: inspectorFace.added ? Math.round(inspectorFace.ins.delay) + " ms" : ""
                    position: inspectorFace.added ? Math.min(1, inspectorFace.ins.delay / 2000) : 0.125
                    origin: 0.125
                    onTurned: (p) => pitchPanel.valueMoved("delay", p * 2000)
                }
                PitchDial {
                    objectName: "pitchAttack"
                    label: "ATTACK"
                    live: inspectorFace.live && inspectorFace.added
                    value: inspectorFace.added ? Math.round(inspectorFace.ins.attack) + " ms" : ""
                    position: inspectorFace.added ? Math.min(1, inspectorFace.ins.attack / 2000) : 0.15
                    origin: 0.15
                    onTurned: (p) => pitchPanel.valueMoved("attack", p * 2000)
                }
            }
        }
    }
