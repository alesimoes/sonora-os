// SPDX-License-Identifier: GPL-3.0-or-later
//
// The selected notes: readout, pitch buttons, dials, added vibrato, split and
// join; with none selected, every note. A dial whose notes differ reads
// "mixed" and changes them only when touched.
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
        readonly property bool several: !none && ins.count > 1
        // Some of the notes have a vibrato of ours; the dials show it.
        readonly property bool shaped: !none && ins.vibratoCount > 0
        readonly property bool sung: !none && ins.sungRate > 0
        function sungText(text) { return sung ? text : "none" }
        function shown(field, text) {
            if (none) return ""
            return ins.mixed && ins.mixed[field] === true ? "mixed" : text()
        }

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
                    text: inspectorFace.none ? "" : inspectorFace.ins.shiftMixed ? "mixed" : pitchPanel.signed(inspectorFace.ins.shift, 0) + " ct"
                    color: "#8fe3c0"
                    font { family: Theme.fontFamily; pixelSize: Theme.textTitle; features: { "tnum": 1 } }
                }
                Text {
                    anchors { left: parent.left; leftMargin: Theme.space3; bottom: parent.bottom; bottomMargin: Theme.space1 }
                    text: inspectorFace.none ? "No notes yet"
                          : inspectorFace.ins.all ? "click a note to edit it alone"
                          : inspectorFace.several ? "pitch moves keep the intervals" : "sung " + inspectorFace.ins.found
                    color: "#5d8f7a"
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
            }

            Row {
                spacing: Theme.space1
                SButton { objectName: "pitchSelectAll"; text: "All"; tip: "Select every note (Select All key)"; implicitWidth: 44; available: pitchPanel.canEdit; onClicked: pitchPanel.selectAllClicked() }
                SButton { objectName: "pitchDown"; text: "-1"; tip: "One semitone down"; implicitWidth: 44; available: inspectorFace.live; onClicked: pitchPanel.nudged(-1) }
                SButton { objectName: "pitchUp"; text: "+1"; tip: "One semitone up"; implicitWidth: 44; available: inspectorFace.live; onClicked: pitchPanel.nudged(1) }
                SButton { objectName: "pitchSplit"; text: "Split"; tip: "Cut the note where you clicked it"; implicitWidth: 60; available: inspectorFace.live; onClicked: pitchPanel.splitClicked() }
                SButton { objectName: "pitchJoin"; text: inspectorFace.several && !inspectorFace.ins.all ? "Join" : "Join next"; tip: "Make one note of the selected ones, or of this one and the next"; implicitWidth: 80; available: inspectorFace.live; onClicked: pitchPanel.joinClicked() }
            }

            Grid {
                anchors.horizontalCenter: parent.horizontalCenter
                columns: 4
                columnSpacing: 5
                rowSpacing: Theme.space1
                PitchDial {
                    objectName: "pitchCentre"
                    label: "CENTRE"
                    live: inspectorFace.live
                    value: inspectorFace.shown("centre", () => Math.round(inspectorFace.ins.centre) + "%")
                    position: inspectorFace.none ? 0 : inspectorFace.ins.centre / 100
                    onTurned: (p) => pitchPanel.valueMoved("centre", p * 100)
                    onBegan: pitchPanel.gestureBegan()
                    onEnded: pitchPanel.gestureEnded()
                }
                PitchDial {
                    objectName: "pitchDrift"
                    label: "DRIFT"
                    live: inspectorFace.live
                    value: inspectorFace.shown("drift", () => Math.round(inspectorFace.ins.drift) + "%")
                    position: inspectorFace.none ? 1 : inspectorFace.ins.drift / 100
                    origin: 1
                    onTurned: (p) => pitchPanel.valueMoved("drift", p * 100)
                    onBegan: pitchPanel.gestureBegan()
                    onEnded: pitchPanel.gestureEnded()
                }
                PitchDial {
                    objectName: "pitchVibrato"
                    label: "SUNG VIB"
                    live: inspectorFace.live
                    value: inspectorFace.shown("vibrato", () => Math.round(inspectorFace.ins.vibrato) + "%")
                    position: inspectorFace.none ? 0.5 : inspectorFace.ins.vibrato / 200
                    origin: 0.5
                    onTurned: (p) => pitchPanel.valueMoved("vibrato", p * 200)
                    onBegan: pitchPanel.gestureBegan()
                    onEnded: pitchPanel.gestureEnded()
                }
                PitchDial {
                    objectName: "pitchTransition"
                    label: "GLIDE"
                    live: inspectorFace.live
                    value: inspectorFace.shown("transition", () => inspectorFace.ins.transition > 0
                           ? Math.round(inspectorFace.ins.transition) + " ms" : "as sung")
                    position: inspectorFace.none ? 0 : inspectorFace.ins.transition / 1000
                    onTurned: (p) => pitchPanel.valueMoved("transition", p * 1000)
                    onBegan: pitchPanel.gestureBegan()
                    onEnded: pitchPanel.gestureEnded()
                }
                PitchDial {
                    objectName: "pitchFormant"
                    label: "FORMANT"
                    live: inspectorFace.live
                    value: inspectorFace.shown("formant", () => pitchPanel.signed(inspectorFace.ins.formant, 0) + " ct")
                    position: inspectorFace.none ? 0.5 : 0.5 + inspectorFace.ins.formant / 1400
                    origin: 0.5
                    onTurned: (p) => pitchPanel.valueMoved("formant", (p - 0.5) * 1400)
                    onBegan: pitchPanel.gestureBegan()
                    onEnded: pitchPanel.gestureEnded()
                }
                PitchDial {
                    objectName: "pitchGain"
                    label: "GAIN"
                    live: inspectorFace.live
                    value: inspectorFace.shown("gain", () => pitchPanel.signed(inspectorFace.ins.gain, 1) + " dB")
                    position: inspectorFace.none ? 0.8 : (inspectorFace.ins.gain + 48) / 60
                    origin: 0.8
                    onTurned: (p) => pitchPanel.valueMoved("gain", Math.round(p * 600 - 480) / 10)
                    onBegan: pitchPanel.gestureBegan()
                    onEnded: pitchPanel.gestureEnded()
                }
                PitchDial {
                    objectName: "pitchTiming"
                    label: "TIMING"
                    visible: pitchPanel.canTime
                    live: inspectorFace.live
                    value: inspectorFace.none ? "" : !inspectorFace.ins.moved ? "as sung"
                           : inspectorFace.shown("timing", () => Math.round(inspectorFace.ins.timing) + "%")
                    position: inspectorFace.none || !inspectorFace.ins.moved ? 0 : inspectorFace.ins.timing / 100
                    onTurned: (p) => pitchPanel.valueMoved("timing", Math.round(p * 100))
                    onBegan: pitchPanel.gestureBegan()
                    onEnded: pitchPanel.gestureEnded()
                }
            }

            // SUNG VIB above scales what the singer did; these replace it.
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: "Turn a dial below to reshape the vibrato from the sung one."
                color: Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
            }

            SButton {
                objectName: "pitchAddVibrato"
                width: parent.width
                text: inspectorFace.added ? "New vibrato: on"
                    : inspectorFace.several && inspectorFace.ins.vibratoCount > 0
                      ? "New vibrato on all (" + inspectorFace.ins.vibratoCount + " of " + inspectorFace.ins.count + " have it)"
                      : "New vibrato"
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
                    live: inspectorFace.live
                    value: inspectorFace.shaped ? inspectorFace.shown("rate", () => Number(inspectorFace.ins.rate).toFixed(1) + " Hz") : inspectorFace.none ? "" : inspectorFace.sungText(Number(inspectorFace.ins.sungRate).toFixed(1) + " Hz")
                    position: inspectorFace.shaped ? inspectorFace.ins.rate / 12 : inspectorFace.sung ? inspectorFace.ins.sungRate / 12 : 5.5 / 12
                    origin: 5.5 / 12
                    onTurned: (p) => pitchPanel.valueMoved("rate", p * 12)
                    onBegan: pitchPanel.gestureBegan()
                    onEnded: pitchPanel.gestureEnded()
                }
                PitchDial {
                    objectName: "pitchDepth"
                    label: "DEPTH"
                    live: inspectorFace.live
                    value: inspectorFace.shaped ? inspectorFace.shown("depth", () => Math.round(inspectorFace.ins.depth) + " ct") : inspectorFace.none ? "" : inspectorFace.sungText(Math.round(inspectorFace.ins.sungDepth) + " ct")
                    position: inspectorFace.shaped ? inspectorFace.ins.depth / 200 : inspectorFace.sung ? Math.min(1, inspectorFace.ins.sungDepth / 200) : 0.15
                    origin: 0.15
                    onTurned: (p) => pitchPanel.valueMoved("depth", p * 200)
                    onBegan: pitchPanel.gestureBegan()
                    onEnded: pitchPanel.gestureEnded()
                }
                PitchDial {
                    objectName: "pitchDelay"
                    label: "DELAY"
                    live: inspectorFace.live
                    value: inspectorFace.shaped ? inspectorFace.shown("delay", () => Math.round(inspectorFace.ins.delay) + " ms") : "--"
                    position: inspectorFace.shaped ? Math.min(1, inspectorFace.ins.delay / 2000) : 0.125
                    origin: 0.125
                    onTurned: (p) => pitchPanel.valueMoved("delay", p * 2000)
                    onBegan: pitchPanel.gestureBegan()
                    onEnded: pitchPanel.gestureEnded()
                }
                PitchDial {
                    objectName: "pitchAttack"
                    label: "ATTACK"
                    live: inspectorFace.live
                    value: inspectorFace.shaped ? inspectorFace.shown("attack", () => Math.round(inspectorFace.ins.attack) + " ms") : "--"
                    position: inspectorFace.shaped ? Math.min(1, inspectorFace.ins.attack / 2000) : 0.15
                    origin: 0.15
                    onTurned: (p) => pitchPanel.valueMoved("attack", p * 2000)
                    onBegan: pitchPanel.gestureBegan()
                    onEnded: pitchPanel.gestureEnded()
                }
            }
        }
    }
