// SPDX-License-Identifier: GPL-3.0-or-later
//
// A hardware-style faceplate laid out from a table (plugin_face_racks.cpp,
// InsertModel.panelFaceSpec): a rack panel in the unit's colour and finish,
// its name plate at the left with the IN switch and the pilot lamp, its
// controls in up to four rows across the middle (big knobs with their
// printed scales, small knobs, bat toggles, rotary selectors, a dial of many
// positions printed along its radius), and, for a
// dynamics unit that publishes its gain reduction, a meter at the right.
// The parts are the designed faceplates' (FaceKnob, FaceToggle, FaceSelector,
// FaceVu): one hand, one look, whichever unit is in the rack.
//
// spec: {product, line, top, bottom, ink, finish, units, look, meter,
//        controls: [{key, label, kind ("K" big knob, "k" small knob, "T"
//        toggle, "S" selector, "D" dial), row, marks, enabledKey, enabledStep, amongKey, among,
//        fromKey, fromPosition, band, column, invert}], covered, curve, trigger}
import QtQuick
import Sonora

FacePanel {
    id: rack
    required property FaceBridge face
    required property var spec
    property bool bypassed: false
    signal bypassClicked()
    readonly property var covered: spec.covered !== undefined ? spec.covered : []
    readonly property var controls: spec.controls !== undefined ? spec.controls : []
    // A meter only for a unit that says it publishes its gain reduction: a
    // dial that could never move would read as a unit that never works.
    readonly property bool metered: spec.meter === true && face.declares("gain_reduction")
    // The detector's level against its trigger point, under that meter.
    readonly property bool triggered: metered && spec.trigger !== undefined && spec.trigger !== "" && face.hasMeter(spec.trigger)
    // The readout window, for a unit that generates rather than reduces: only
    // when the plug-in declares the meter the table names.
    readonly property bool readout: spec.readout !== undefined && spec.readout !== "" && face.hasMeter(spec.readout)
    // A window that draws the unit's own curve from its controls (AS Bass Mono):
    // it reads parameters only, so there is no meter to wait for; or the cuts it
    // publishes (AS Resonance): flat until the first frame.
    readonly property bool curved: spec.curve === "bass_mono" || spec.curve === "resonance"
    // Two windows that read the plug-in's own meters (AS Imager, AS Tuner). The
    // tuner's sits in the free right half of its lower row and takes no room.
    readonly property bool imaging: spec.curve === "imager" && face.hasMeter("correlation")
    readonly property bool tuning: spec.curve === "tuner" && face.hasMeter("heard")
    // The rider's own fader (AS Vocal Rider), narrower than the other windows.
    readonly property bool riding: spec.curve === "rider" && face.hasMeter("ride")
    // Two bars (COMP and CEIL) for a unit with two gain-reduction meters,
    // when it publishes both: the master finisher (ADR-0356).
    readonly property bool twin: spec.twinGr === true && face.declares("gain_reduction") &&
                                 face.hasMeter("gr_ceiling")

    // Where the rows of controls run, and where each row sits.
    readonly property real fieldLeft: 196
    readonly property real fieldRight: metered || readout ? width - earWidth - 16 - 170 - 14
                                       : curved || imaging ? width - earWidth - 16 - 260 - 14
                                       : riding ? width - earWidth - 16 - 110 - 14
                                       : twin ? width - earWidth - 16 - 86 - 14 : width - earWidth - 18
    readonly property var rowsUsed: {
        const seen = []
        for (let i = 0; i < controls.length; ++i) if (seen.indexOf(controls[i].row) < 0) seen.push(controls[i].row)
        seen.sort()
        return seen
    }
    function rowY(row) {
        const n = rowsUsed.length, at = rowsUsed.indexOf(row)
        // Two rows in a 2U panel: the lower row's switch scales rise 28 px above its hub and the
        // upper row's names hang 47 px under their hub, so the rows are 82 px apart or they overlap.
        const two = spec.units === 2 ? [0.285, 0.775] : [0.34, 0.77]
        const marks = [[0.5], two, [0.25, 0.57, 0.84], [0.17, 0.43, 0.64, 0.86]][Math.max(0, Math.min(3, n - 1))]
        return height * marks[Math.max(0, Math.min(marks.length - 1, at))]
    }
    // A control pinned under a row-0 control (column) takes that one's place, not a slot of its row.
    function pinned(c) { return c.column !== undefined && c.column >= 0 }
    // The two further conditions of a control (FaceControl::among_key, from_key). A
    // parameter the insert does not report (step -1) hides nothing.
    function alsoLive(c) {
        if (c.amongKey !== undefined && c.amongKey !== "") {
            const step = rack.face.now(c.amongKey).step
            if (step >= 0 && c.among.indexOf(step) < 0) return false
        }
        if (c.fromKey !== undefined && c.fromKey !== "" && rack.face.has(c.fromKey) &&
                rack.face.now(c.fromKey).position < c.fromPosition) return false
        return true
    }
    function inRow(row) { return controls.filter(c => c.row === row && !pinned(c)) }
    function slotX(row, index) {
        const n = Math.max(1, inRow(row).length)
        return fieldLeft + (index + 0.5) * (fieldRight - fieldLeft) / n
    }
    // The width one control of a row has for its words.
    function pitch(c) { return (fieldRight - fieldLeft) / Math.max(1, inRow(pinned(c) ? 0 : c.row).length) }
    // Whether a small knob's value goes under its name: not in the lowest row of a 2U
    // panel, nor between the three rows of a 3U one. There it stands over the knob.
    function valueUnder(row) {
        return rowY(row) + smallSize / 2 + 26 <= height && (spec.units === 4 || rowsUsed.length <= 2)
    }
    // A band's lettering: the colour its node has on a response graph. No band: the panel's ink.
    function bandInk(c) {
        if (c.band === undefined || c.band <= 0) return rack.ink
        // A multiband's bands have the colours of its crossover strip (BandStrip).
        const bands = face.inserts !== null ? face.inserts.panelBands : undefined
        if (bands !== undefined && bands.active === true) {
            const col = bands.columns[c.band - 1]
            return Theme.bandColours[col !== undefined ? col.slot : 3]
        }
        return Theme["graphBand" + ((c.band - 1) % 8)]
    }
    // Where a dial's name sits: under the lowest of its radial words, never closer than a plain knob's.
    function dialLabelY(marks, spread) {
        if (marks.length > 8) return 50
        let longest = 0
        for (let i = 0; i < marks.length; ++i) longest = Math.max(longest, String(marks[i]).length)
        const drop = Math.max(0, -Math.cos(spread * Math.PI / 180)) * (28 + longest * 5)
        return Math.max(34, Math.min(60, drop + 14))
    }
    // How far apart a rotary selector prints its words: more words, or longer, need a wider arc.
    // Two long words (ENHANCE, GENERATE) meet in the middle of the usual arc.
    function longPair(marks) { return marks.length === 2 && Math.max(String(marks[0]).length, String(marks[1]).length) >= 8 }
    function selectorSpread(marks) {
        const n = marks.length
        if (longPair(marks)) return 56
        return n <= 2 ? 50 : n === 3 ? 70 : n === 4 ? 112 : 80
    }
    readonly property int bigSize: spec.units === 2 ? 42 : spec.units === 4 ? 44 : 48
    readonly property int smallSize: spec.units === 2 ? 24 : 28

    objectName: "faceplate_rack"
    height: spec.units === 2 ? 166 : spec.units === 4 ? 332 : 249
    paintTop: spec.top
    paintBottom: spec.bottom
    ink: spec.ink
    finish: spec.finish !== undefined ? spec.finish : "paint"
    screws: [[38, 12], [38, height - 12], [width - 38, 12], [width - 38, height - 12]]

    // The name plate: ours, in the panel's own ink.
    Column {
        x: 40; y: rack.height < 200 ? 10 : rack.height * 0.16
        width: 148
        spacing: 3
        Text {
            objectName: "faceRackProduct"
            text: rack.spec.product
            // A long name shrinks to the plate rather than run into the first knob's scale.
            width: 148; elide: Text.ElideNone
            fontSizeMode: Text.HorizontalFit; minimumPixelSize: 11
            color: rack.ink
            font { family: Theme.fontFamily; pixelSize: 17; weight: Font.Black; letterSpacing: 1.6 }
        }
        Rectangle { width: 120; height: 1.5; color: rack.ink; opacity: 0.7 }
        Text {
            text: rack.spec.line
            color: rack.ink
            font { family: Theme.fontFamily; pixelSize: 10; letterSpacing: 1.6 }
        }
        Text {
            text: "SONORA ENGINEERING"
            color: rack.ink; opacity: 0.8
            font { family: Theme.fontFamily; pixelSize: 9; letterSpacing: 1.4 }
        }
        // Held for as long as it is true, not a passing status line.
        Text {
            objectName: "faceWarning"
            readonly property var told: rack.spec.warning !== undefined && rack.spec.warning !== ""
                                        ? rack.face.meterValues[rack.spec.warning] : undefined
            visible: told !== undefined && told.valid === true && told.value >= 0.5
            text: visible ? rack.spec.warningText : ""
            width: 148; wrapMode: Text.WordWrap
            color: "#ffb347"
            font { family: Theme.fontFamily; pixelSize: 11; weight: Font.Bold }
        }
    }
    // IN: the insert's bypass; the lamp is lit while the unit is in circuit.
    FaceToggle {
        objectName: "facePower"
        face: rack.face
        x: 62 - width / 2; y: rack.height - height - (rack.height < 200 ? 2 : 10)
        up: !rack.bypassed
        upLabel: "IN"; ink: rack.ink; labelPx: 10
        hint: rack.bypassed ? "Out of circuit (bypassed). Click to put it in" : "In circuit. Click to bypass"
        onFlipped: rack.bypassClicked()
    }
    Rectangle {
        objectName: "faceLamp"
        x: 110; y: rack.height - 46; width: 14; height: 14; radius: 7
        color: "#c8cbce"; border.color: "#6b6e72"
        Rectangle {
            anchors.centerIn: parent
            width: 9; height: 9; radius: 4.5
            color: rack.bypassed ? "#5a1512" : "#e8402f"
            border.color: rack.bypassed ? "#3a0d0b" : "#ff8a7a"
        }
    }

    Repeater {
        model: rack.controls
        Item {
            id: slot
            required property var modelData
            required property int index
            readonly property int place: rack.inRow(modelData.row).findIndex(c => c.key === modelData.key)
            readonly property bool big: modelData.kind === "K"
            // A control gated on another (a Modern-only knob on Classic, a macro on a role with
            // no path for it, true peak without the look-ahead) is not drawn while its condition
            // does not hold: a greyed knob read as a control that is broken (owner, 2026-12-27).
            // Its slot stays its own, so the others do not move when it comes and goes. The
            // face decides, QML only binds.
            readonly property bool live: (modelData.enabledKey === undefined || modelData.enabledKey === "" ||
                                          rack.face.now(modelData.enabledKey).step === modelData.enabledStep) &&
                                         rack.alsoLive(modelData)
            enabled: live
            visible: live
            readonly property color lettering: rack.bandInk(modelData)
            x: rack.pinned(modelData) ? rack.slotX(0, modelData.column) : rack.slotX(modelData.row, place)
            y: rack.rowY(modelData.row)
            Loader {
                sourceComponent: slot.modelData.kind === "T" ? toggle : slot.modelData.kind === "S" ? selector
                                 : slot.modelData.kind === "D" ? (slot.modelData.key === "voice" ? voices : dial) : knob
            }
            Component {
                id: knob
                Item {
                    FaceKnob {
                        face: rack.face; param: slot.modelData.key
                        x: -size / 2; y: -size / 2 - (slot.big ? 6 : 4)
                        look: slot.big ? rack.spec.look : "mini"
                        invert: slot.modelData.invert === true
                        size: slot.big ? rack.bigSize : rack.smallSize
                        marks: slot.big ? slot.modelData.marks : []
                        ticks: slot.big
                        markPx: 9; markRadius: size / 2 + 11; ink: rack.ink
                        pointerColour: rack.spec.look === "knurled" && slot.big ? "#2a2a2c" : "#f4f1e6"
                    }
                    Text {
                        x: -width / 2
                        y: (slot.big ? rack.bigSize / 2 + 14 : rack.smallSize / 2 + 3)
                        objectName: "faceLabel_" + slot.modelData.key
                        text: slot.modelData.label
                        color: slot.lettering
                        font { family: Theme.fontFamily; pixelSize: slot.big ? 10 : 9; letterSpacing: 1.2
                               weight: slot.big ? Font.Bold : Font.DemiBold }
                    }
                    // The value with its unit, always there: a scale, or none at all, does not
                    // say how many dB, Hz or ms the knob stands at. A big knob has it between
                    // the ends of its scale and its name, a small one under its name or, where
                    // the rows are too close for that, over the knob.
                    Text {
                        objectName: "faceValue_" + slot.modelData.key
                        width: rack.pitch(slot.modelData) - 4
                        x: -width / 2
                        y: slot.big ? rack.bigSize / 2 + 2
                                    : rack.valueUnder(slot.modelData.row) ? rack.smallSize / 2 + 14
                                                                          : -rack.smallSize / 2 - 15
                        horizontalAlignment: Text.AlignHCenter
                        fontSizeMode: Text.HorizontalFit; minimumPixelSize: 7
                        text: rack.face.now(slot.modelData.key).text
                        color: rack.ink
                        font { family: Theme.fontFamily; pixelSize: 9; features: { "tnum": 1 } }
                    }
                }
            }
            Component {
                id: toggle
                FaceToggle {
                    face: rack.face; param: slot.modelData.key
                    x: -width / 2; y: -height / 2
                    mini: true
                    downLabel: slot.modelData.label; ink: slot.lettering; labelPx: 9
                }
            }
            Component {
                id: dial
                Item {
                    FaceSelector {
                        face: rack.face; param: slot.modelData.key
                        size: 40
                        x: -size / 2; y: -size / 2
                        marks: slot.modelData.marks; spread: slot.modelData.marks.length > 8 ? 150 : 115; radial: true
                        ink: rack.ink; markPx: 8
                    }
                    Text {
                        x: -width / 2; y: rack.dialLabelY(slot.modelData.marks, 115)
                        text: slot.modelData.label
                        color: rack.ink
                        font { family: Theme.fontFamily; pixelSize: 10; letterSpacing: 1.2; weight: Font.Bold }
                    }
                }
            }
            // Fourteen names crowd a dial: AS Amp's VOICE is a list.
            Component {
                id: voices
                Item {
                    FaceHeadPartsVoiceList {
                        face: rack.face; param: slot.modelData.key
                        width: Math.min(132, rack.pitch(slot.modelData) - 8); height: 26
                        x: -width / 2; y: -height / 2
                        names: slot.modelData.marks
                        popupParent: rack
                    }
                    Text {
                        x: -width / 2; y: 20
                        text: slot.modelData.label
                        color: rack.ink
                        font { family: Theme.fontFamily; pixelSize: 10; letterSpacing: 1.2; weight: Font.Bold }
                    }
                }
            }
            Component {
                id: selector
                Item {
                    FaceSelector {
                        face: rack.face; param: slot.modelData.key
                        size: 30
                        x: -size / 2; y: -size / 2 + 4
                        marks: slot.modelData.marks; spread: rack.selectorSpread(slot.modelData.marks); ink: rack.ink
                        markPx: slot.modelData.marks.length >= 4 || rack.longPair(slot.modelData.marks) ? 8 : 9
                    }
                    Text {
                        x: -width / 2; y: 24
                        text: slot.modelData.label
                        color: slot.lettering
                        font { family: Theme.fontFamily; pixelSize: 9; letterSpacing: 1.2; weight: Font.DemiBold }
                    }
                }
            }
        }
    }

    FaceTwinBars {
        objectName: "faceTwinBars"
        visible: rack.twin
        x: rack.width - rack.earWidth - 16 - width
        y: (rack.height - height) / 2
        ink: rack.ink
        comp: rack.face.meterValues["gr"] !== undefined ? rack.face.meterValues["gr"] : ({ valid: false, value: 0 })
        ceil: rack.face.meterValues["gr_ceiling"] !== undefined ? rack.face.meterValues["gr_ceiling"] : ({ valid: false, value: 0 })
    }

    FaceVu {
        objectName: "faceVu"
        visible: rack.metered
        x: rack.width - rack.earWidth - 16 - width
        y: (rack.height - height - (rack.triggered ? triggerBar.height + 6 : 0)) / 2
        width: 170; height: 95
        wordmark: rack.spec.product
        readonly property var gr: rack.face.meter("gain_reduction")
        valid: gr.valid === true
        value: -gr.value
        caption: "GAIN REDUCTION"
    }

    FaceTriggerBar {
        id: triggerBar
        objectName: "faceTriggerBar"
        visible: rack.triggered
        x: rack.width - rack.earWidth - 16 - width
        y: (rack.height + 95 + 6 - height) / 2
        width: 170
        ink: rack.ink
        level: rack.triggered && rack.face.meterValues[rack.spec.trigger] !== undefined
               ? rack.face.meterValues[rack.spec.trigger] : ({ valid: false, value: 0 })
    }

    FaceBassMonoCurve {
        objectName: "faceBassMonoWindow"
        visible: rack.spec.curve === "bass_mono"
        x: rack.width - rack.earWidth - 16 - width
        y: (rack.height - height) / 2
        face: rack.face
        bypassed: rack.bypassed
        ink: rack.ink
    }

    FaceImagerWindow {
        objectName: "faceImagerWindow"
        visible: rack.imaging
        x: rack.width - rack.earWidth - 16 - width
        y: (rack.height - height) / 2
        face: rack.face
        ink: rack.ink
    }

    FaceTunerWindow {
        objectName: "faceTunerWindow"
        visible: rack.tuning
        x: rack.width - rack.earWidth - 16 - width
        y: rack.height - height - 14
        face: rack.face
        ink: rack.ink
    }

    Loader {
        active: rack.spec.curve === "resonance"
        x: rack.width - rack.earWidth - 16 - 260
        y: (rack.height - 200) / 2
        sourceComponent: FaceResonanceCurve {
            objectName: "faceResonanceWindow"
            face: rack.face
            bypassed: rack.bypassed
        }
    }

    FaceRiderFader {
        objectName: "faceRiderFader"
        visible: rack.riding
        x: rack.width - rack.earWidth - 16 - width
        y: (rack.height - height) / 2
        face: rack.face
        bypassed: rack.bypassed
    }

    FaceReadout {
        objectName: "faceReadout"
        visible: rack.readout
        x: rack.width - rack.earWidth - 16 - width
        y: (rack.height - height) / 2
        face: rack.face
        numberId: rack.spec.readout !== undefined ? rack.spec.readout : ""
        barId: rack.spec.bar !== undefined ? rack.spec.bar : ""
        caption: numberId === "note_hz" ? "NOTE / ADDED" : "FOLLOWING / SUB LEVEL"
        ink: rack.ink
    }
}
