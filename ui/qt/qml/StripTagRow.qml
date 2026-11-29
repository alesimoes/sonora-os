// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tag row at the top of a channel strip (out of ChannelStrip.qml): the
// folder tag (its name; a click closes the folder into one card) and the
// VCA tag (the names of the VCAs that hold the track), side by side. It
// reads the strip (`strip`) and owns none of its state.
import QtQuick
import Sonora

Item {
    required property Item strip
    id: tagRow
    height: 12
    Rectangle {
        visible: strip.folderIndex >= 0
        objectName: strip.isBus ? "" : "folderTag" + strip.track
        x: 0
        width: strip.vcaNames !== "" ? tagRow.width / 2 - 1 : tagRow.width
        height: 12
        radius: Theme.radiusSmall
        color: Theme.sunken
        border.color: Theme.borderStrong
        Text {
            anchors { fill: parent; leftMargin: 2; rightMargin: 2 }
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            text: strip.folderIndex < 0 ? "" : "\u25BE " + strip.mixer.folders[strip.folderIndex].name
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
        }
        MouseArea {
            anchors.fill: parent
            enabled: strip.folderIndex >= 0
            onClicked: strip.mixer.toggleFolderOpen(strip.folderIndex)
        }
    }
    Rectangle {
        visible: strip.vcaNames !== ""
        objectName: strip.isBus ? "" : "vcaTag" + strip.track
        x: strip.folderIndex >= 0 ? tagRow.width / 2 + 1 : 0
        width: strip.folderIndex >= 0 ? tagRow.width / 2 - 1 : tagRow.width
        height: 12
        radius: Theme.radiusSmall
        color: Theme.caution
        Text {
            anchors { fill: parent; leftMargin: 2; rightMargin: 2 }
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            text: strip.vcaNames
            color: Theme.textOnAccent
            font { family: Theme.fontFamily; pixelSize: Theme.textCaption; weight: Font.DemiBold }
        }
    }
}
