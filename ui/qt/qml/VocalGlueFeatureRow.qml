// SPDX-License-Identifier: GPL-3.0-or-later
//
// One of the nine Seat feature rows (docs/design/vocal-glue-window.md 2.3):
// the name, a bar filled to distance / (2 x tolerance) with a tick at 1 x
// tolerance, the value, the target, a verdict chip that always carries its
// word, and one line of the analyzer's residual note, as given. A feature
// that was not measured reads "not measured", never a zero; the ducking row
// reads "off, not judged" and has no bar and no chip.
import QtQuick
import Sonora

Column {
    id: row
    required property var feature
    property bool expanded: false
    readonly property bool judged: feature.judged
    readonly property color toneColour: feature.tone === "within" ? Theme.toneWithin
                                        : feature.tone === "close" ? Theme.toneClose
                                        : feature.tone === "beyond" ? Theme.toneBeyond : Theme.borderStrong
    objectName: "vgFeature_" + feature.field
    spacing: 0

    Item {
        width: parent.width
        height: 28
        Text {
            id: nameText
            width: 128
            anchors.verticalCenter: parent.verticalCenter
            text: row.feature.name
            elide: Text.ElideRight
            color: row.judged ? Theme.text : Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textBody }
        }
        Rectangle {
            id: bar
            visible: row.judged
            anchors { left: nameText.right; right: readoutText.left; verticalCenter: parent.verticalCenter
                      leftMargin: Theme.space2; rightMargin: Theme.space2 }
            height: 10
            radius: 3
            color: Theme.sunken
            Rectangle {
                width: parent.width * row.feature.fill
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
            objectName: "vgReadout_" + row.feature.field
            anchors { right: targetText.left; verticalCenter: parent.verticalCenter; rightMargin: Theme.space2 }
            width: 104
            horizontalAlignment: Text.AlignRight
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: 10
            text: row.feature.readout
            color: row.judged ? Theme.text : Theme.textTertiary
            font { family: Theme.fontFamily; pixelSize: Theme.textBody; features: { "tnum": 1 } }
        }
        Text {
            id: targetText
            anchors { right: chip.left; verticalCenter: parent.verticalCenter; rightMargin: Theme.space2 }
            width: 96
            elide: Text.ElideRight
            text: row.feature.target
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
        }
        Rectangle {
            id: chip
            objectName: "vgChip_" + row.feature.field
            anchors { right: chevron.left; verticalCenter: parent.verticalCenter; rightMargin: Theme.space1 }
            width: 72
            height: 20
            radius: 4
            visible: row.feature.word.length > 0
            color: row.toneColour
            Text {
                anchors.centerIn: parent
                text: row.feature.word
                color: Theme.textOnAccent
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.Bold }
            }
        }
        Text {
            id: chevron
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            width: 24
            horizontalAlignment: Text.AlignHCenter
            visible: row.judged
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
        visible: row.feature.note.length > 0
        text: row.feature.note
        elide: Text.ElideRight
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    Text {
        width: parent.width
        height: visible ? 24 : 0
        visible: row.expanded && row.feature.rule.length > 0
        leftPadding: Theme.space3
        verticalAlignment: Text.AlignVCenter
        text: row.feature.rule
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
}
