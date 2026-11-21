// SPDX-License-Identifier: GPL-3.0-or-later
//
// The result of a neural fit (docs/design/tone-match-neural.md 2): the tier
// badge, which of the two results was kept, and one row per feature with its
// residual against its gate, a verdict chip that always carries its word, and
// the analyzer's own reason when the feature is not WITHIN. The word is never
// better than the measurement; this draws what the model says.
import QtQuick
import Sonora

Column {
    id: result
    required property var nc
    readonly property var v: nc.view
    objectName: "toneTierResult"
    visible: v.showResult
    height: visible ? implicitHeight : 0
    spacing: Theme.space1

    Item {
        width: parent.width
        height: 28
        Text {
            id: head
            anchors.verticalCenter: parent.verticalCenter
            text: "RESULT"
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textOverline; weight: Font.Bold; letterSpacing: 0.6 }
        }
        ToneMatchTierBadge {
            objectName: "toneBadge"
            anchors { left: head.right; verticalCenter: parent.verticalCenter; leftMargin: Theme.space2 }
            badge: result.v.badge
        }
        Text {
            objectName: "toneKeptLine"
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            text: result.v.keptText
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }

    Repeater {
        model: result.v.features
        Column {
            id: row
            required property var modelData
            readonly property color toneColour: modelData.tone === "within" ? Theme.toneWithin
                                                : modelData.tone === "close" ? Theme.toneClose : Theme.toneBeyond
            width: result.width
            Item {
                width: parent.width
                height: 40
                Text {
                    id: nameText
                    objectName: "toneFeatureName_" + row.modelData.name
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(152, parent.width * 0.3)
                    elide: Text.ElideRight
                    text: row.modelData.name
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textBody }
                }
                Text {
                    objectName: "toneFeatureResidual_" + row.modelData.name
                    anchors { left: nameText.right; right: chip.left; verticalCenter: parent.verticalCenter
                              leftMargin: Theme.space2; rightMargin: Theme.space2 }
                    elide: Text.ElideRight
                    text: row.modelData.residual
                    color: Theme.text
                    font { family: Theme.fontFamily; pixelSize: Theme.textSmall; features: { "tnum": 1 } }
                }
                Rectangle {
                    id: chip
                    objectName: "toneFeatureChip_" + row.modelData.name
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    width: 72
                    height: 20
                    radius: 4
                    color: row.toneColour
                    Text {
                        anchors.centerIn: parent
                        text: row.modelData.chip
                        color: Theme.textOnAccent
                        font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.Bold }
                    }
                }
            }
            Text {
                objectName: "toneFeatureReason_" + row.modelData.name
                visible: row.modelData.reason.length > 0
                width: parent.width
                height: visible ? implicitHeight : 0
                leftPadding: Theme.space3
                wrapMode: Text.Wrap
                text: row.modelData.reason
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
        }
    }
    Row {
        spacing: Theme.space2
        SButton {
            objectName: "toneKeepBest"
            visible: result.v.enabled.keepBest
            height: 32
            width: 128
            text: "Keep best so far"
            active: true
            onClicked: result.nc.keepBest()
        }
    }
}
