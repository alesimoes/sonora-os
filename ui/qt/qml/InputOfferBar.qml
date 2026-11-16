// SPDX-License-Identifier: GPL-3.0-or-later
//
// After a device is picked in Preferences (ADR-0272): "10 inputs, 2 tracks:
// make 8 more?". Held until answered or dismissed, never made on its own, as
// a pick must not add tracks silently. The tracks are the New Tracks rows
// "N mono audio tracks", one undo step, on the inputs no track uses.
import QtQuick
import Sonora

Rectangle {
    id: bar
    required property ShellModel shell
    required property SessionModel session
    objectName: "inputOfferBar"
    visible: session.inputOffer > 0
    width: row.implicitWidth + 2 * Theme.space3
    height: 34
    radius: Theme.radius
    color: Theme.panel
    border.color: Theme.borderStrong

    Row {
        id: row
        anchors.centerIn: parent
        spacing: Theme.space2
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: bar.session.captureChannels() + " inputs, " + bar.session.trackCount
                  + " tracks: make " + bar.session.inputOffer + " more?"
            color: Theme.text
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
        SButton {
            objectName: "inputOfferMake"
            text: "Make " + bar.session.inputOffer + " mono"
            implicitHeight: 22
            active: true
            onClicked: bar.shell.invokeWith("track.new", -1, bar.session.inputOffer + ":mono:audio;;1")
        }
        SButton {
            objectName: "inputOfferDismiss"
            text: "Not now"
            implicitHeight: 22
            onClicked: bar.session.dismissInputOffer()
        }
    }
}
