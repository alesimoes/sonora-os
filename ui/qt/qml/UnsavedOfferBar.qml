// SPDX-License-Identifier: GPL-3.0-or-later
//
// "Untitled 3 was never saved. Recover it?" (unsaved_offer.h). Held until
// answered, over the footer, and in nobody's way: it covers no window and
// takes no keys.
import QtQuick
import Sonora

Rectangle {
    id: bar
    // UnsavedOffer, or null where it is not wired.
    property var offer: null
    objectName: "unsavedOfferBar"
    visible: offer !== null && offer.text.length > 0
    width: row.implicitWidth + 2 * Theme.space3
    height: column.implicitHeight + 2 * Theme.space2
    radius: Theme.radius
    color: Theme.panel
    border.color: Theme.caution

    Column {
        id: column
        anchors.centerIn: parent
        spacing: Theme.space1
        Row {
            id: row
            spacing: Theme.space2
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: bar.offer !== null ? bar.offer.text : ""
                color: Theme.text
                font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
            }
            SButton {
                objectName: "unsavedOfferRecover"
                text: "Recover"
                implicitHeight: 22
                active: true
                onClicked: bar.offer.recover()
            }
            SButton {
                objectName: "unsavedOfferDismiss"
                text: "Not now"
                implicitHeight: 22
                onClicked: bar.offer.dismiss()
            }
        }
        Text {
            objectName: "unsavedOfferProblem"
            visible: text.length > 0
            width: row.implicitWidth
            wrapMode: Text.WordWrap
            text: bar.offer !== null ? bar.offer.problem : ""
            color: Theme.alarm
            font { family: Theme.fontFamily; pixelSize: Theme.textSmall }
        }
    }
}
