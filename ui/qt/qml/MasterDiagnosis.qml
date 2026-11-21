// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master Assistant's DIAGNOSIS block (docs/design/master-assistant-window.md
// 2.3 to 2.5): four readout tiles, the 27-band chart with its tolerance band
// and ghost ticks, the worst band in words, and the stereo row. A band that was
// not measured is an empty slot, never a zero bar.
import QtQuick
import Sonora

Column {
    id: block
    required property var v
    spacing: Theme.space1
    readonly property int centre: 68
    readonly property real pxPerDb: 8

    function toneColour(t) {
        return t === "within" ? Theme.toneWithin : t === "close" ? Theme.toneClose
               : t === "beyond" ? Theme.toneBeyond : Theme.borderStrong
    }

    Item {
        width: parent.width
        height: 20
        Text {
            text: "DIAGNOSIS"
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
        }
        Text {
            objectName: "masterCurveText"
            anchors.right: parent.right
            text: block.v.curveText
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }

    Row {
        spacing: Theme.space2
        Repeater {
            model: block.v.tiles
            Rectangle {
                required property var modelData
                required property int index
                objectName: "masterTile_" + index
                width: (block.width - 3 * Theme.space2) / 4
                height: 64
                radius: Theme.radiusSmall
                color: Theme.raised
                border.color: Theme.borderSubtle
                Text {
                    x: Theme.space2; y: Theme.space1
                    text: modelData.value
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textReadout; features: { "tnum": 1 } }
                }
                Text {
                    x: Theme.space2; y: 42
                    width: parent.width - 2 * Theme.space2
                    text: modelData.caption
                    elide: Text.ElideRight
                    color: Theme.textSecondary
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                }
                MasterChip {
                    anchors { right: parent.right; top: parent.top; margins: Theme.space1 }
                    word: modelData.chip
                    tone: modelData.tone
                }
            }
        }
    }

    Rectangle {
        objectName: "masterChart"
        width: parent.width
        height: 136
        color: Theme.sunken
        border.color: Theme.borderSubtle
        Repeater {
            model: block.v.bands
            Item {
                required property var modelData
                required property int index
                objectName: "masterBand_" + index
                x: index * parent.width / 27
                width: parent.width / 27
                height: parent.height
                Rectangle {  // the tolerance band
                    visible: modelData.valid
                    width: parent.width
                    height: 2 * modelData.tolerance * block.pxPerDb
                    y: block.centre - modelData.tolerance * block.pxPerDb
                    color: Theme.raised
                }
                Rectangle {  // the bar, clipped at 6 dB with a cap
                    visible: modelData.valid
                    width: 16
                    x: (parent.width - 16) / 2
                    readonly property real mag: Math.min(Math.abs(modelData.deviation), 6) * block.pxPerDb
                    height: Math.max(mag, 1)
                    y: modelData.deviation >= 0 ? block.centre - height : block.centre
                    color: block.toneColour(modelData.tone)
                }
                Rectangle {  // the cap that says the bar is clipped
                    visible: modelData.valid && Math.abs(modelData.deviation) > 6
                    width: 16; height: 2
                    x: (parent.width - 16) / 2
                    y: modelData.deviation >= 0 ? block.centre - 6 * block.pxPerDb - 2 : block.centre + 6 * block.pxPerDb
                    color: Theme.toneBeyond
                }
                Rectangle {  // the ghost tick: where the mix was before the chain
                    visible: modelData.valid && modelData.hasBefore
                    width: 16; height: 2
                    x: (parent.width - 16) / 2
                    y: block.centre - Math.max(-6, Math.min(6, modelData.before)) * block.pxPerDb - 1
                    color: Theme.textSecondary
                }
                MouseArea {
                    id: hover
                    anchors.fill: parent
                    hoverEnabled: true
                }
                Text {
                    visible: hover.containsMouse
                    z: 3
                    x: Math.min(0, parent.parent.width - width - parent.x)
                    y: 2
                    text: modelData.tip
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
                }
            }
        }
        Rectangle {  // zero: the curve
            width: parent.width; height: 1
            y: block.centre
            color: Theme.borderStrong
        }
    }
    Text {
        objectName: "masterWorstBand"
        text: block.v.worstBand
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }

    Repeater {
        model: block.v.stereo
        Row {
            required property var modelData
            required property int index
            objectName: "masterStereo_" + index
            spacing: Theme.space2
            Text {
                width: 120
                text: modelData.label
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Text {
                text: modelData.readout
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
            }
            MasterChip { word: modelData.chip; tone: modelData.tone; height: 16 }
        }
    }
}
