// SPDX-License-Identifier: GPL-3.0-or-later
//
// One step of the proposed chain as a card (docs/design/tone-match.md 2.5): a
// summary, 136 x 112. Click selects it, and its full parameter list opens
// below as the Insert panel's cells. The ghost card stands where an amp would
// be when no capture is installed, so the chain's shape stays visible. The
// edited dot says a value changed after the match; "NC model" is shown only
// for a model whose manifest licence is non-commercial.
import QtQuick
import Sonora

Rectangle {
    id: card
    required property var step
    property bool selected: false
    signal clicked()
    objectName: step.ghost ? "chainCard_ghost" : "chainCard_" + step.step

    width: 136
    height: 112
    radius: 4
    color: step.ghost ? "transparent" : Theme.raised
    border.width: 1
    border.color: selected ? Theme.accent : (step.ghost ? Theme.borderStrong : Theme.borderSubtle)

    Text {
        x: Theme.space2; y: Theme.space1
        width: parent.width - 2 * Theme.space2
        height: 16
        text: card.step.role
        color: Theme.textSecondary
        elide: Text.ElideRight
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    Text {
        x: Theme.space2; y: 20
        width: parent.width - 2 * Theme.space2
        height: 20
        text: card.step.name
        color: card.step.ghost ? Theme.textSecondary : Theme.text
        elide: Text.ElideMiddle
        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
    }
    Text {
        visible: card.step.ghost
        x: Theme.space2; y: 44
        width: parent.width - 2 * Theme.space2
        wrapMode: Text.Wrap
        text: card.step.ghostText
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
    Column {
        visible: !card.step.ghost
        x: Theme.space2; y: 44
        width: parent.width - 2 * Theme.space2
        Text {
            width: parent.width; height: 20
            text: card.step.readout1
            elide: Text.ElideRight
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
        }
        Text {
            width: parent.width; height: 20
            text: card.step.readout2
            elide: Text.ElideRight
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
        }
    }
    Rectangle {  // edited dot
        visible: card.step.edited
        objectName: "chainEditedDot"
        x: parent.width - 6 - Theme.space1; y: Theme.space1
        width: 6; height: 6; radius: 3
        color: Theme.caution
    }
    Rectangle {  // NC tag
        visible: card.step.ncTag
        objectName: "chainNcTag"
        x: Theme.space2; y: parent.height - 16 - Theme.space1
        width: 56; height: 16; radius: 2
        color: "transparent"
        border.width: 1
        border.color: Theme.caution
        Text {
            anchors.centerIn: parent
            text: "NC model"
            color: Theme.caution
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
        }
        MouseArea {
            id: ncArea
            anchors.fill: parent
            hoverEnabled: true
        }
        Tip {
            text: "This model's licence is non-commercial. Check it before you use the result commercially."
            shown: ncArea.containsMouse
        }
    }
    MouseArea {
        anchors.fill: parent
        enabled: !card.step.ghost
        onClicked: card.clicked()
    }
}
