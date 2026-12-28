// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Channel, third column: the compressor over the gate and expander, each
// with its own reduction ladder. The compressor's threshold is printed
// reversed (clockwise is lower, so more reduction).
import QtQuick
import Sonora

Item {
    id: col
    required property FaceBridge face
    required property ConsoleSkin skin
    property bool bypassed: false
    width: 280
    height: 544

    readonly property var gr: face.meterValues["gr"]
    readonly property var gateGr: face.meterValues["gate_gr"]

    Rectangle { x: 0; y: 40; width: 1; height: 500; color: col.skin.rule }
    Rectangle { x: 6; y: 283; width: 268; height: 1; color: col.skin.rule }

    FaceChannelLabel { skin: col.skin; cx: 14 + implicitWidth / 2; y: 46; text: "COMPRESSOR"; px: 11 }
    FaceLitButton { face: col.face; param: "comp_in"; text: "IN"; x: 200; y: 44; width: 34; height: 22 }
    FaceChannelKnob { skin: col.skin;
        face: col.face; param: "comp_ratio"; cx: 46; cy: 106; size: 46; capColour: col.skin.capWhite
        marks: ["1", "10", "∞"]
    }
    FaceChannelKnob { skin: col.skin;
        face: col.face; param: "comp_threshold"; cx: 126; cy: 106; size: 46; capColour: col.skin.capWhite
        marks: ["0", "-20", "-40"]; invert: true
    }
    FaceChannelKnob { skin: col.skin;
        face: col.face; param: "comp_release"; cx: 206; cy: 106; size: 46; capColour: col.skin.capWhite
        marks: [".1", ".6", "4"]
    }
    FaceChannelLabel { skin: col.skin; cx: 46; y: 140; text: "RATIO" }
    FaceChannelLabel { skin: col.skin; cx: 126; y: 140; text: "THRESH dB" }
    FaceChannelLabel { skin: col.skin; cx: 206; y: 140; text: "RELEASE s" }
    FaceLitButton { face: col.face; param: "comp_fast"; text: "FAST ATT"; x: 18; y: 167; width: 56; height: 26 }
    FaceLitButton { face: col.face; param: "comp_soft"; text: "SOFT"; x: 82; y: 167; width: 56; height: 26 }
    FaceLitButton { face: col.face; param: "comp_lin_release"; text: "LIN REL"; x: 146; y: 167; width: 56; height: 26 }
    FaceChannelKnob { skin: col.skin;
        face: col.face; param: "comp_makeup"; cx: 46; cy: 232; size: 40; capColour: col.skin.capWhite; marks: ["0", "+24"]
    }
    FaceChannelKnob { skin: col.skin;
        face: col.face; param: "comp_mix"; cx: 126; cy: 232; size: 40; capColour: col.skin.capWhite; marks: ["0", "50", "100"]
    }
    FaceChannelLabel { skin: col.skin; cx: 46; y: 262; text: "MAKE-UP dB" }
    FaceChannelLabel { skin: col.skin; cx: 126; y: 262; text: "MIX %" }
    FaceLitButton { face: col.face; param: "link"; text: "LINK"; x: 174; y: 224; width: 48; height: 26 }

    FaceChannelLabel { skin: col.skin; cx: 253; y: 66; text: "GR" }
    FaceLadder {
        ink: col.skin.ink
        objectName: "faceChannelGr"
        x: 246; y: 82; segments: 20; falling: true; floorDb: 0; ceilDb: 20
        valid: col.gr !== undefined && col.gr.valid === true && !col.bypassed
        value: valid ? col.gr.value : 0
    }
    Repeater {
        model: [0, 6, 12, 20]
        Text {
            required property int modelData
            x: 260; y: 82 + modelData / 20 * 178 - height / 2
            text: modelData
            color: col.skin.ink
            font { family: Theme.fontFamily; pixelSize: 8 }
        }
    }

    FaceChannelLabel { skin: col.skin; cx: 14 + implicitWidth / 2; y: 290; text: "GATE / EXPANDER"; px: 11 }
    FaceLitButton { face: col.face; param: "gate_in"; text: "IN"; x: 200; y: 288; width: 34; height: 22 }
    FaceChannelKnob { skin: col.skin;
        face: col.face; param: "gate_threshold"; cx: 46; cy: 350; size: 46; capColour: col.skin.capGate
        marks: ["-60", "-30", "0"]
    }
    FaceChannelKnob { skin: col.skin;
        face: col.face; param: "gate_range"; cx: 126; cy: 350; size: 46; capColour: col.skin.capGate
        marks: ["0", "20", "40"]
    }
    FaceChannelKnob { skin: col.skin;
        face: col.face; param: "gate_release"; cx: 206; cy: 350; size: 46; capColour: col.skin.capGate
        marks: [".1", ".6", "4"]
    }
    FaceChannelLabel { skin: col.skin; cx: 46; y: 384; text: "THRESH dB" }
    FaceChannelLabel { skin: col.skin; cx: 126; y: 384; text: "RANGE dB" }
    FaceChannelLabel { skin: col.skin; cx: 206; y: 384; text: "RELEASE s" }
    FaceLitButton { face: col.face; param: "gate_mode"; chooses: 0; text: "GATE"; x: 18; y: 413; width: 56; height: 24 }
    FaceLitButton { face: col.face; param: "gate_mode"; chooses: 1; text: "EXPAND"; x: 78; y: 413; width: 56; height: 24 }
    FaceLitButton { face: col.face; param: "gate_fast"; text: "FAST ATT"; x: 146; y: 413; width: 56; height: 24 }
    FaceChannelKnob { skin: col.skin;
        face: col.face; param: "gate_hold"; cx: 46; cy: 480; size: 40; capColour: col.skin.capGate; marks: ["0", "2"]
    }
    FaceChannelKnob { skin: col.skin;
        face: col.face; param: "gate_hysteresis"; cx: 126; cy: 480; size: 40; capColour: col.skin.capGate; marks: ["0", "10", "20"]
    }
    FaceChannelLabel { skin: col.skin; cx: 46; y: 510; text: "HOLD s" }
    FaceChannelLabel { skin: col.skin; cx: 126; y: 510; text: "HYSTERESIS" }
    FaceLitButton { face: col.face; param: "external_sc"; text: "EXT KEY"; x: 172; y: 456; width: 54; height: 24 }
    FaceLitButton { face: col.face; param: "listen"; text: "LISTEN"; x: 172; y: 488; width: 54; height: 24 }

    FaceChannelLabel { skin: col.skin; cx: 253; y: 306; text: "RED" }
    FaceLadder {
        ink: col.skin.ink
        objectName: "faceChannelGateGr"
        x: 246; y: 322; segments: 20; falling: true; floorDb: 0; ceilDb: 40
        valid: col.gateGr !== undefined && col.gateGr.valid === true && !col.bypassed
        value: valid ? col.gateGr.value : 0
    }
    Repeater {
        model: [0, 10, 24, 40]
        Text {
            required property int modelData
            x: 260; y: 322 + modelData / 40 * 178 - height / 2
            text: modelData
            color: col.skin.ink
            font { family: Theme.fontFamily; pixelSize: 8 }
        }
    }
}
