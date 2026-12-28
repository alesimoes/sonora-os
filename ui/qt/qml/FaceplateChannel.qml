// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Channel: the faceplate of our console channel strip (ADR-0406,
// docs/design/console-channel). 868 x 544 design pixels: filters, EQ,
// dynamics, meters and output, with the signal chain printed in the header
// and redrawn as the order and the filters' place change. Original drawing.
import QtQuick
import Sonora

FacePanel {
    id: strip
    required property FaceBridge face
    readonly property ConsoleSkin skin: faceSkin
    property bool bypassed: false
    signal bypassClicked()
    readonly property int designWidth: 868
    readonly property int designHeight: 544
    readonly property var covered: ["input", "phase", "hpf_freq", "hpf_q", "lpf_freq", "lpf_q", "filter_pos",
        "order", "eq_type", "eq_in", "hf_gain", "hf_freq", "hf_q", "hf_bell", "hmf_gain", "hmf_freq", "hmf_q",
        "lmf_gain", "lmf_freq", "lmf_q", "lf_gain", "lf_freq", "lf_q", "lf_bell", "comp_in", "comp_ratio",
        "comp_threshold", "comp_release", "comp_fast", "comp_soft", "comp_lin_release", "comp_makeup", "comp_mix",
        "link", "gate_in", "gate_threshold", "gate_range", "gate_release", "gate_mode", "gate_fast", "gate_hold",
        "gate_hysteresis", "external_sc", "listen", "output"]

    function sectionIn(key) { return face.now(key).step === 1 }
    // The stages in the order the audio passes them.
    readonly property var stages: {
        const feed = face.now("filter_pos").step
        const filterOn = face.now("hpf_freq").position > 0.064 || face.now("lpf_freq").position < 0.9345
        const filter = { name: "FILTER", on: filterOn }
        const eq = [{ name: "EQ", on: sectionIn("eq_in") }]
        if (feed === 1) eq.unshift(filter)
        const dyn = [{ name: "GATE", on: sectionIn("gate_in") }, { name: "COMP", on: sectionIn("comp_in") }]
        if (feed === 2) dyn.unshift({ name: "KEY FILTER", on: filterOn })
        const body = face.now("order").step === 1 ? eq.concat(dyn) : dyn.concat(eq)
        const head = feed === 0 ? [{ name: "IN" }, filter] : [{ name: "IN" }]
        return head.concat(body, [{ name: "OUT" }])
    }
    readonly property var inm: face.meterValues["in"]
    readonly property var outm: face.meterValues["out"]

    objectName: "faceplate_channel"
    width: designWidth
    height: designHeight
    ears: false
    ConsoleSkin {
        id: faceSkin
        modern: strip.face.inserts !== null && strip.face.inserts.consoleModern
    }
    paintTop: faceSkin.panelTop
    paintBottom: faceSkin.panelBottom
    ink: faceSkin.ink
    finish: "grain"
    screws: [[12, 12], [856, 12], [12, 532], [856, 532]]

    Text {
        x: 24; y: 10
        text: "AS Channel"
        color: strip.ink
        font { family: Theme.fontFamily; pixelSize: 15; weight: Font.Bold; letterSpacing: 1.2 }
    }
    Text {
        x: 146; y: 14
        text: "CONSOLE STRIP"
        color: strip.ink
        font { family: Theme.fontFamily; pixelSize: 9; letterSpacing: 2 }
    }
    FaceChain { objectName: "faceChannelChain"; ink: faceSkin.ink; x: 290; y: 10; stages: strip.stages }
    FaceLitButton {
        face: strip.face; hostId: "unit"; text: "IN"; lamp: "#f0524f"; lit: !strip.bypassed
        hint: "In or bypass"
        x: 796; y: 8; width: 44; height: 24
        onClicked: strip.bypassClicked()
    }
    Rectangle { x: 6; y: 36; width: 856; height: 1; color: faceSkin.rule }

    FaceChannelFilters { skin: strip.skin; face: strip.face }
    Rectangle { x: 139; y: 40; width: 1; height: 500; color: faceSkin.rule }
    FaceChannelEq { skin: strip.skin; face: strip.face; bypassed: strip.bypassed; x: 140 }
    FaceChannelDynamics { skin: strip.skin; face: strip.face; bypassed: strip.bypassed; x: 500 }
    Rectangle { x: 779; y: 40; width: 1; height: 500; color: faceSkin.rule }

    FaceChannelLabel { skin: strip.skin; cx: 824; y: 46; text: "OUTPUT"; px: 11 }
    FaceChannelLabel { skin: strip.skin; cx: 804; y: 68; text: "IN" }
    FaceChannelLabel { skin: strip.skin; cx: 844; y: 68; text: "OUT" }
    FaceLadder {
        ink: faceSkin.ink
        objectName: "faceChannelIn"
        x: 799; y: 88; segments: 36
        valid: strip.inm !== undefined && strip.inm.valid === true && !strip.bypassed
        value: valid ? strip.inm.value : -120
    }
    FaceLadder {
        ink: faceSkin.ink
        objectName: "faceChannelOut"
        x: 839; y: 88; segments: 36
        valid: strip.outm !== undefined && strip.outm.valid === true && !strip.bypassed
        value: valid ? strip.outm.value : -120
    }
    Repeater {
        model: [0, 9, 18, 30, 60]
        FaceChannelLabel { skin: strip.skin;
            required property int modelData
            cx: 824; y: 88 + modelData / 60 * 322 - height / 2
            px: 8
            text: modelData === 0 ? "0" : "-" + modelData
        }
    }
    FaceChannelKnob {
        skin: strip.skin; face: strip.face; param: "output"; cx: 820; cy: 466; size: 48; capColour: faceSkin.capWhite
        marks: ["-20", "0", "+20"]
    }
    FaceChannelLabel { skin: strip.skin; cx: 820; y: 510; text: "OUTPUT dB" }
}
