// SPDX-License-Identifier: GPL-3.0-or-later
//
// One of the five Tone Match meters (docs/design/tone-match.md 2.3): the
// feature's name, a bar filled to distance / (2 x tolerance) with a tick at
// 1 x tolerance, the worst row's value, a verdict chip that always carries
// its word, and one line of residual note. A meter with nothing measured
// reads "not measured", never a zero. Expanded, each row shows its own value.
import QtQuick
import Sonora

Column {
    id: row
    required property var meter
    property bool expanded: false
    readonly property color toneColour: meter.tone === "within" ? Theme.toneWithin
                                        : meter.tone === "close" ? Theme.toneClose
                                        : meter.tone === "beyond" ? Theme.toneBeyond : Theme.borderStrong
    objectName: "toneMeter_" + meter.name
    spacing: 0
    opacity: meter.greyed ? 0.6 : 1.0

    Item {
        width: parent.width
        height: 32
        Text {
            id: nameText
            x: 0
            width: 128
            anchors.verticalCenter: parent.verticalCenter
            text: row.meter.name + (row.meter.bestSoFar ? "  (best so far)" : "")
            elide: Text.ElideRight
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
        Rectangle {
            id: bar
            anchors { left: nameText.right; right: readoutText.left; verticalCenter: parent.verticalCenter
                      leftMargin: Theme.space2; rightMargin: Theme.space2 }
            height: 10
            radius: 3
            color: Theme.sunken
            Rectangle {
                width: parent.width * row.meter.fill
                height: parent.height
                radius: 3
                color: row.toneColour
            }
            Rectangle {  // 1 x tolerance
                x: parent.width / 2
                width: 1
                height: parent.height
                color: Theme.text
            }
        }
        Text {
            id: readoutText
            anchors { right: chip.left; verticalCenter: parent.verticalCenter; rightMargin: Theme.space2 }
            width: 112
            horizontalAlignment: Text.AlignRight
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: 10
            text: row.meter.readout
            color: row.meter.tone === "none" ? Theme.textSecondary : Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textBody; features: { "tnum": 1 } }
        }
        Rectangle {
            id: chip
            objectName: "toneChip_" + row.meter.name
            anchors { right: chevron.left; verticalCenter: parent.verticalCenter; rightMargin: Theme.space1 }
            width: 72
            height: 20
            radius: 4
            visible: row.meter.word.length > 0
            // A residual (the drum window's body pitch) is a known limit, not a
            // result: a word with no fill and no verdict colour.
            readonly property bool residual: row.meter.residual === true
            color: residual ? "transparent" : row.toneColour
            border.width: residual ? 1 : 0
            border.color: Theme.borderStrong
            Text {
                anchors.centerIn: parent
                text: row.meter.word
                color: chip.residual ? Theme.textSecondary : Theme.textOnAccent
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.Bold }
            }
        }
        Text {
            id: chevron
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            width: 24
            horizontalAlignment: Text.AlignHCenter
            visible: row.meter.rows.length > 1
            text: row.expanded ? "-" : "+"
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textBody; weight: Font.Bold }
            MouseArea {
                anchors.fill: parent
                anchors.margins: -4
                onClicked: row.expanded = !row.expanded
            }
        }
    }
    Text {
        width: parent.width
        height: visible ? 16 : 0
        visible: row.meter.note.length > 0
        text: row.meter.note
        elide: Text.ElideRight
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    Repeater {
        model: row.expanded ? row.meter.rows : []
        Item {
            required property var modelData
            width: row.width
            height: 24
            Text {
                x: Theme.space3
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width * 0.55
                elide: Text.ElideRight
                text: modelData.label
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            Text {
                anchors { right: parent.right; verticalCenter: parent.verticalCenter; rightMargin: Theme.space1 }
                text: modelData.readout + "  of  " + modelData.tolerance
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
            }
        }
    }
}
