// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Channel, second column: the equaliser. The curve, then one row a band,
// HF at the top: gain, frequency and Q (printed reversed, clockwise wider),
// with BELL on the outer bands.
import QtQuick
import Sonora

Item {
    id: col
    required property FaceBridge face
    required property ConsoleSkin skin
    property bool bypassed: false
    // Type A stops at 15 dB and Q 2.5, type B at 18 dB and Q 4; the knobs'
    // travel ends there too (insert_param_range.cpp), so the scale says it.
    readonly property bool typeB: face.now("eq_type").step === 1
    // The design's x figures are the panel's.
    width: 360
    height: 544

    FaceChannelLabel { skin: col.skin; cx: 14 + implicitWidth / 2; y: 46; text: "EQUALISER"; px: 11 }
    FaceLitButton { face: col.face; param: "eq_type"; chooses: 0; text: "TYPE A"; x: 212; y: 44; width: 48; height: 22 }
    FaceLitButton { face: col.face; param: "eq_type"; chooses: 1; text: "TYPE B"; x: 262; y: 44; width: 48; height: 22 }
    FaceLitButton { face: col.face; param: "eq_in"; text: "EQ"; x: 318; y: 44; width: 34; height: 22 }
    FaceChannelCurve { skin: col.skin; face: col.face; bypassed: col.bypassed; x: 10; y: 70 }

    Repeater {
        model: [{ name: "HF", band: "hf", cap: col.skin.capHf, cy: 198, bell: true, unit: "kHz",
                  marks: ["1.5", "2.7", "4.9", "8.9", "16"] },
                { name: "HMF", band: "hmf", cap: col.skin.capHmf, cy: 296, bell: false, unit: "kHz",
                  marks: [".6", "1.1", "2", "3.8", "7"] },
                { name: "LMF", band: "lmf", cap: col.skin.capLmf, cy: 394, bell: false, unit: "kHz",
                  marks: [".2", ".38", ".7", "1.3", "2.5"] },
                { name: "LF", band: "lf", cap: col.skin.capLf, cy: 492, bell: true, unit: "Hz",
                  marks: ["30", "59", "116", "229", "450"] }]
        Item {
            id: row
            required property var modelData
            // The band's name on a chip of its own colour (the design).
            Rectangle {
                objectName: "faceBandChip_" + row.modelData.band
                x: 10; y: row.modelData.cy - 38; width: 40; height: 18; radius: 3
                color: row.modelData.cap
                border.color: "#111111"
                Text {
                    anchors.centerIn: parent
                    text: row.modelData.name
                    color: "#ffffff"
                    font { family: Theme.fontFamily; pixelSize: 10; weight: Font.Bold; letterSpacing: 0.6 }
                }
            }
            FaceLitButton {
                visible: row.modelData.bell
                face: col.face; param: row.modelData.bell ? row.modelData.band + "_bell" : ""; text: "BELL"
                hostId: "none_" + row.modelData.band
                x: 10; y: row.modelData.cy - 2; width: 40; height: 24
            }
            FaceChannelKnob { skin: col.skin;
                face: col.face; param: row.modelData.band + "_gain"; cx: 100; cy: row.modelData.cy; size: 44
                capColour: row.modelData.cap; marks: col.typeB ? ["-18", "0", "+18"] : ["-15", "0", "+15"]
            }
            FaceChannelLabel { skin: col.skin; cx: 100; y: row.modelData.cy + 34; text: "GAIN dB" }
            FaceChannelKnob { skin: col.skin;
                face: col.face; param: row.modelData.band + "_freq"; cx: 200; cy: row.modelData.cy; size: 44
                capColour: row.modelData.cap; marks: row.modelData.marks
            }
            FaceChannelLabel { skin: col.skin; cx: 200; y: row.modelData.cy + 34; text: "FREQ " + row.modelData.unit }
            FaceChannelKnob { skin: col.skin;
                face: col.face; param: row.modelData.band + "_q"; cx: 302; cy: row.modelData.cy; size: 34
                capColour: row.modelData.cap; marks: [col.typeB ? "4" : "2.5", "0.5"]; invert: true; ticks: false
            }
            FaceChannelLabel { skin: col.skin; cx: 302; y: row.modelData.cy + 34; text: "Q" }
        }
    }
}
