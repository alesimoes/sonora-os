// SPDX-License-Identifier: GPL-3.0-or-later
//
// The three stage bands of the Tone Match Drum window
// (docs/design/tone-match-drum.md 5): Shape as cards over the plugin's own
// parameters, Timbre as one card, and Voice as the reserved card. The Voice
// card has no controls, is not focusable and says why: its place is drawn so
// the layout does not move when the stage lands. Selecting a Shape card opens
// its values as the Insert panel's own cells (ADR-0304).
import QtQuick
import Sonora

Column {
    id: block
    required property var tm
    required property Item popupParent
    readonly property var v: tm.view
    spacing: Theme.space2
    objectName: "toneDrumStages"

    component BandTitle: Item {
        property string title
        property string note
        width: parent.width
        height: 20
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: parent.title
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
        }
        Text {
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            text: parent.note
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }

    BandTitle { title: "SHAPE"; note: "the plugin's own fixed processing" }
    Flickable {
        width: parent.width
        height: block.v.shape.length > 0 ? 112 : 0
        contentWidth: shapeRow.width
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Row {
            id: shapeRow
            spacing: Theme.space2
            Repeater {
                model: block.v.shape
                ChainStepCard {
                    required property var modelData
                    required property int index
                    width: 112
                    step: ({ step: index, role: modelData.role, name: modelData.name, readout1: modelData.readout1,
                             readout2: modelData.readout2, edited: modelData.edited, ncTag: modelData.ncTag,
                             ghost: modelData.ghost, ghostText: modelData.ghostText })
                    selected: !modelData.ghost && index === block.tm.selectedCard
                    onClicked: block.tm.selectCard(index)
                }
            }
        }
    }
    Column {  // the selected Shape card's values
        width: parent.width
        visible: block.tm.sections.length > 0
        Repeater {
            model: block.tm.sections
            InsertParamSection {
                width: block.width
                inserts: block.tm
                popupParent: block.popupParent
            }
        }
    }

    Row {
        spacing: Theme.space2
        Column {
            spacing: Theme.space1
            Text {
                text: "TIMBRE"
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
            }
            ChainStepCard {
                objectName: "drumTimbreCard"
                step: ({ step: -1, role: block.v.timbre.role, name: block.v.timbre.name,
                         readout1: block.v.timbre.readout1, readout2: block.v.timbre.readout2,
                         edited: false, ncTag: block.v.timbre.ncTag, ghost: block.v.timbre.ghost,
                         ghostText: block.v.timbre.ghostText })
            }
        }
        Column {
            spacing: Theme.space1
            Text {
                text: "VOICE"
                color: Theme.textTertiary
                font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
            }
            Rectangle {  // reserved, disabled, never focusable
                id: voice
                objectName: "drumVoiceCard"
                width: 136
                height: 112
                radius: 4
                color: "transparent"
                border.width: 1
                border.color: Theme.borderStrong
                activeFocusOnTab: false
                Column {
                    x: Theme.space2; y: Theme.space1
                    width: parent.width - 2 * Theme.space2
                    spacing: 2
                    Text {
                        width: parent.width; height: 16
                        text: block.v.voice.role
                        color: Theme.textTertiary
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    }
                    Text {
                        width: parent.width; height: 20
                        text: block.v.voice.name
                        color: Theme.textTertiary
                        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                    }
                    Text {
                        objectName: "drumVoiceStatus"
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: block.v.voice.readout1
                        color: Theme.textTertiary
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: block.v.voice.readout2
                        color: Theme.textTertiary
                        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
                    }
                }
                MouseArea {  // hover only, for the tooltip: it takes no click
                    id: voiceHover
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.NoButton
                }
                Tip { text: block.v.voice.tooltip; shown: voiceHover.containsMouse }
            }
        }
    }
}
