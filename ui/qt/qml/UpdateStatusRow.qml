// SPDX-License-Identifier: GPL-3.0-or-later
//
// The About window's update line (ADR-0344; plan section 2): the state in
// plain words, "Check now" (consent for that one check, even when the
// level is Off), the release notes, a download when there is a package for
// this install. There is no install button yet: installing from Sonora is
// a later version, and a click there would only say so.
import QtQuick
import Sonora

Column {
    id: row
    required property var updates
    spacing: Theme.space1

    Text {
        objectName: "updateStateText"
        width: row.width
        text: row.updates.stateText
        wrapMode: Text.Wrap
        color: row.updates.warning ? Theme.caution : Theme.text
        font { family: Theme.fontFamily; pixelSize: Theme.textBody }
    }
    Row {
        spacing: Theme.space1
        SButton {
            objectName: "updateCheckNow"
            visible: row.updates.configured
            enabled: row.updates.state !== "checking" && row.updates.state !== "downloading"
            text: "Check now"; implicitWidth: 110; implicitHeight: 26
            onClicked: row.updates.checkNow()
        }
        SButton {
            objectName: "updateDownload"
            visible: row.updates.canDownload
            text: "Download"; implicitWidth: 110; implicitHeight: 26
            onClicked: row.updates.download()
        }
        SButton {
            objectName: "updateCancel"
            visible: row.updates.state === "checking" || row.updates.state === "downloading"
            text: "Cancel"; implicitWidth: 80; implicitHeight: 26
            onClicked: row.updates.cancel()
        }
        SButton {
            objectName: "updateNotes"
            visible: row.updates.notesUrl.length > 0
            text: "Release notes"; implicitWidth: 120; implicitHeight: 26
            onClicked: Qt.openUrlExternally(row.updates.notesUrl)
        }
    }
    Text {
        objectName: "updateBlocked"
        width: row.width
        visible: row.updates.state === "ready" && row.updates.installBlockedReason.length > 0
        text: row.updates.installBlockedReason
        wrapMode: Text.Wrap
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.textCaption }
    }
}
