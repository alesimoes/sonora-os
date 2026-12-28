// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Channel, first column: input and polarity, the high and low pass with
// their Q, where the filters feed and the order of dynamics and equaliser.
// Both filters are OFF at the end of their travel.
import QtQuick
import Sonora

Item {
    id: col
    required property FaceBridge face
    required property ConsoleSkin skin
    width: 140
    height: 544

    FaceChannelLabel { skin: col.skin; cx: 74; y: 42; text: "INPUT" }
    FaceChannelKnob { skin: col.skin;
        face: col.face; param: "input"; cx: 74; cy: 96; size: 40; capColour: col.skin.capWhite
        marks: ["-20", "0", "+20"]
    }
    FaceLitButton { face: col.face; param: "phase"; text: "PHASE"; x: 50; y: 133; width: 48; height: 24 }

    FaceChannelLabel { skin: col.skin; cx: 74; y: 160; text: "FILTERS 12 dB/oct" }
    FaceChannelKnob { skin: col.skin;
        face: col.face; param: "hpf_freq"; cx: 74; cy: 208; size: 40; capColour: col.skin.capFilter
        marks: ["off", "38", "90", "210", "500"]; markRadius: 25
    }
    FaceChannelLabel { skin: col.skin; cx: 74; y: 236; text: "HIGH PASS Hz" }
    FaceChannelLabel { skin: col.skin; cx: 40; y: 265; text: "HP Q" }
    FaceChannelKnob { skin: col.skin;
        face: col.face; param: "hpf_q"; cx: 94; cy: 271; size: 28; capColour: col.skin.capFilter
        marks: ["0.5", "3"]; ticks: false
    }
    FaceChannelKnob { skin: col.skin;
        face: col.face; param: "lpf_freq"; cx: 74; cy: 334; size: 40; capColour: col.skin.capFilter
        marks: ["3", "4.7", "7.3", "11.5", "off"]; markRadius: 25
    }
    FaceChannelLabel { skin: col.skin; cx: 74; y: 362; text: "LOW PASS kHz" }
    FaceChannelLabel { skin: col.skin; cx: 40; y: 391; text: "LP Q" }
    FaceChannelKnob { skin: col.skin;
        face: col.face; param: "lpf_q"; cx: 94; cy: 397; size: 28; capColour: col.skin.capFilter
        marks: ["0.5", "3"]; ticks: false
    }

    FaceChannelLabel { skin: col.skin; cx: 74; y: 431; text: "FILTERS FEED" }
    Repeater {
        model: ["PATH", "EQ", "KEY"]
        FaceLitButton {
            required property int index
            required property string modelData
            face: col.face; param: "filter_pos"; chooses: index; text: modelData
            x: 23 + 36 * index; y: 452; width: 34; height: 24
        }
    }
    FaceChannelLabel { skin: col.skin; cx: 74; y: 486; text: "ORDER" }
    Repeater {
        model: ["DYN>EQ", "EQ>DYN"]
        FaceLitButton {
            required property int index
            required property string modelData
            face: col.face; param: "order"; chooses: index; text: modelData
            x: 22 + 53 * index; y: 509; width: 51; height: 24
        }
    }
}
