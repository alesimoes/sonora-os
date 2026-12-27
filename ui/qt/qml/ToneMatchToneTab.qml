// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone tab (docs/design/tone-match-neural.md 6): the fitted tone's name,
// tier and licence tag, the A/B between the reference, the model and the
// native chain, and the plugin's ten post-model controls on the Insert
// panel's own sections and cells (ADR-0304). Nothing here changes the strip:
// the values are staged until Apply writes them with the model as one undo
// step. The A/B and its loudness readout are off, with the reason, while no
// render path exists for the preview.
import QtQuick
import Sonora

Column {
    id: tone
    required property var nc
    // Where a drop-down draws its list (an item that does not clip).
    property Item popupParent: null
    readonly property var v: nc.view
    readonly property var en: v.enabled
    readonly property bool present: v.toneStatus.length === 0
    objectName: "toneToneTab"
    spacing: Theme.space2

    Item {  // name, tier, licence tag
        width: parent.width
        height: 28
        visible: tone.present
        Text {
            id: nameText
            objectName: "toneToneName"
            anchors.verticalCenter: parent.verticalCenter
            text: "Tone name  \"" + tone.v.toneName + "\""
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textBody; weight: Font.DemiBold }
        }
        ToneMatchTierBadge {
            objectName: "toneToneBadge"
            anchors { left: nameText.right; verticalCenter: parent.verticalCenter; leftMargin: Theme.space2 }
            badge: tone.v.badge
        }
        Rectangle {  // NC model: the tag, with its tooltip
            id: ncTag
            objectName: "toneNcTag"
            visible: tone.v.ncTag
            anchors { left: nameText.right; verticalCenter: parent.verticalCenter; leftMargin: 128 + 2 * Theme.space2 }
            width: 56
            height: 16
            radius: 3
            color: "transparent"
            border.color: Theme.caution
            Text {
                anchors.centerIn: parent
                text: "NC model"
                color: Theme.caution
                font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.Bold }
            }
            MouseArea { id: ncArea; anchors.fill: parent; hoverEnabled: true }
            Tip {
                objectName: "toneNcTip"
                text: tone.v.ncTooltip
                shown: ncArea.containsMouse
            }
        }
    }

    Text {  // the empty state, and the reason Apply is off
        objectName: "toneToneEmpty"
        visible: !tone.present
        width: parent.width
        height: visible ? implicitHeight : 0
        wrapMode: Text.Wrap
        text: tone.v.toneStatus
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
    }

    Rectangle {  // the plugin's refusals: a banner, never a meter row
        objectName: "tonePluginBanner"
        visible: tone.v.pluginWarning.length > 0
        width: parent.width
        height: visible ? bannerText.implicitHeight + 2 * Theme.space2 : 0
        radius: Theme.radiusSmall
        color: Theme.alarmSurface
        border.color: Theme.alarm
        Text {
            id: bannerText
            x: Theme.space2; y: Theme.space2
            width: parent.width - 2 * Theme.space2
            wrapMode: Text.Wrap
            text: tone.v.pluginWarning
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }
    Text {  // information, not a warning: the plugin plays
        objectName: "tonePluginInfo"
        visible: tone.v.pluginInfo.length > 0
        width: parent.width
        height: visible ? implicitHeight : 0
        wrapMode: Text.Wrap
        text: tone.v.pluginInfo
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }

    Row {  // A/B: three sources, loudness matched when a render path exists
        visible: tone.present
        spacing: Theme.space2
        Repeater {
            model: ["Reference", "Model", "Native chain"]
            SButton {
                required property int index
                required property string modelData
                objectName: "toneAb_" + index
                width: 120
                height: 28
                text: modelData
                active: tone.v.abSource === index
                // Drawn only when the tone can be rendered for listening (en.ab).
                visible: tone.en.ab
                available: tone.en.ab
                tip: tone.v.abNote
                onClicked: if (available) tone.nc.setAbSource(index)
            }
        }
    }
    Text {
        objectName: "toneAbNote"
        visible: tone.present && tone.v.abNote.length > 0
        width: parent.width
        height: visible ? implicitHeight : 0
        wrapMode: Text.Wrap
        text: tone.v.abNote
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }

    Column {  // INPUT AND GATE, MODEL, TRIM EQ, LEVEL: ADR-0304 sections and cells
        width: parent.width
        visible: tone.present
        Repeater {
            model: tone.nc.sections
            InsertParamSection {
                width: tone.width
                inserts: tone.nc
                popupParent: tone.popupParent
            }
        }
    }
    Text {
        objectName: "toneEditedNote"
        visible: tone.present && tone.v.state === "edited_after_fit"
        width: parent.width
        height: visible ? implicitHeight : 0
        wrapMode: Text.Wrap
        text: tone.v.status
        color: Theme.caution
        font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
    }
}
